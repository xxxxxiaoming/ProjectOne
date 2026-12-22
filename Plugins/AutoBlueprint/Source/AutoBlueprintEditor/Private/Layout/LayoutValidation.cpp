#include "Layout/LayoutValidation.h"

#include "Assets/ResourceType.h"
#include "Widgets/InstanceProperties/InstanceProperties.h"
#include "Widgets/WidgetTypeRegistry.h"
#include "Widgets/WidgetClassReference.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "Engine/Font.h"
#include "HAL/FileManager.h"
#include "Layout/LayoutSchemaValidator.h"
#include "Dom/JsonValue.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/Archive.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectGlobals.h"

namespace AutoBlueprint
{
namespace
{
	using FObject = TSharedPtr<FJsonObject>;
	using FValue = TSharedPtr<FJsonValue>;
	constexpr int32 MaxJsonChars = 1024 * 1024;
	constexpr int32 MaxNestedLayers = 128;

	// Unity builds combine .cpp files; keep this helper distinct from the other validator.
	void AddLayoutValidationError(FAutoBlueprintValidationResult& R, const FString& Code, const FString& Path,
		const FString& Message, const FString& Widget = FString(), const FString& Asset = FString())
	{
		if (R.Diagnostics.Num() >= 64)
		{
			return;
		}

		FAutoBlueprintDiagnostic& D = R.Diagnostics.AddDefaulted_GetRef();

		D.Code = Code;
		D.JsonPath = Path;
		D.Message = Message;
		D.WidgetName = Widget;
		D.AssetPath = Asset;
	}

	// Read raw file bytes with a size limit; used for both layout files and source images.
	// JSON parsing and image decoding are performed by the callers.
	bool ReadBounded(const FString& Path, int64 Limit, TArray<uint8>& Bytes)
	{
		TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Path));

		if (!Reader || Reader->TotalSize() < 0 || Reader->TotalSize() > Limit)
		{
			return false;
		}

		Bytes.SetNumUninitialized(static_cast<int32>(Reader->TotalSize()));
		if (Bytes.Num())
		{
			Reader->Serialize(Bytes.GetData(), Bytes.Num());
		}

		return !Reader->IsError();
	}

	// Check validation and create a full path for 'Relative'
	bool ProjectFile(const FString& Relative, const FString& Allowed, FString& Full)
	{
		if (!FPaths::IsRelative(Relative) || Relative.Contains(TEXT("\\")) || Relative.Contains(TEXT(":")))
		{
			return false;
		}

		TArray<FString> Parts;

		Relative.ParseIntoArray(Parts, TEXT("/"), false);
		for (const FString& Part : Parts)
		{
			if (Part.IsEmpty() || Part == TEXT(".") || Part == TEXT(".."))
			{
				return false;
			}
		}

		Full = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), Relative));

		FPaths::NormalizeFilename(Full);

		FString Root = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), Allowed));

		FPaths::NormalizeDirectoryName(Root);

		return Relative.StartsWith(Allowed + TEXT("/"), ESearchCase::CaseSensitive)
			&& Full.StartsWith(Root + TEXT("/"), ESearchCase::CaseSensitive);
	}

	// Bound nesting before the JSON deserializer allocates a recursive object graph.
	bool SafeJson(const FString& Json)
	{
		int32 Depth = 0;
		bool bString = false, bEscape = false;

		for (TCHAR C : Json)
		{
			if (bString)
			{
				if (bEscape)
				{
					bEscape = false;
				}
				else if (C == TEXT('\\'))
				{
					bEscape = true;
				}
				else if (C == TEXT('"'))
				{
					bString = false;
				}
			}
			else if (C == TEXT('"'))
			{
				bString = true;
			}
			else if (C == TEXT('{') || C == TEXT('['))
			{
				if (++Depth > MaxNestedLayers)
				{
					return false;
				}
			}
			else if (C == TEXT('}') || C == TEXT(']'))
			{
				--Depth;
			}
		}

		return true;
	}

	FLayoutValue Convert(const FValue& V)
	{
		FLayoutValue R;

		switch (V->Type)
		{
		case EJson::String:
			R.Kind = ELayoutValueKind::String;
			R.String = V->AsString();
			break;

		case EJson::Number:
			R.Kind = ELayoutValueKind::Number;
			R.Number = V->AsNumber();
			break;

		case EJson::Boolean:
			R.Kind = ELayoutValueKind::Boolean;
			R.bBoolean = V->AsBool();
			break;

		case EJson::Array:
			R.Kind = ELayoutValueKind::Array;
			for (const FValue& E : V->AsArray())
			{
				R.Elements.Add(Convert(E));
			}

			break;

		case EJson::Object:
			for (const auto& P : V->AsObject()->Values)
			{
				R.Fields.Add(P.Key, MakeShared<FLayoutValue>(Convert(P.Value)));
			}

			break;

		default:
			R.Kind = ELayoutValueKind::Null;
			break;
		}

		return R;
	}

	bool NewPackage(const FString& Package, const FString& Path, FAutoBlueprintValidationResult& R)
	{
		FString Filename;
		FText Reason;

		if (!Package.StartsWith(TEXT("/Game/UI/"), ESearchCase::CaseSensitive)
			|| !FPackageName::IsValidLongPackageName(Package, false, &Reason)
			|| !FPackageName::TryConvertLongPackageNameToFilename(Package, Filename, FPackageName::GetAssetPackageExtension()))
		{
			AddLayoutValidationError(R, TEXT("INVALID_PACKAGE_PATH"), Path, TEXT("Expected a long package name below /Game/UI/."), FString(), Package);
			return false;
		}

		if (FindPackage(nullptr, *Package) || FPackageName::DoesPackageExist(Package) || IFileManager::Get().FileExists(*Filename))
		{
			AddLayoutValidationError(R, TEXT("ASSET_ALREADY_EXISTS"), Path, TEXT("Package exists in memory or on disk."), FString(), Package);
			return false;
		}

		return true;
	}

	UObject* ExistingAsset(const FString& Path, UClass* Class, const FString& JsonPath, FAutoBlueprintValidationResult& R)
	{
		FText Reason;

		if (!Path.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive) || !FPackageName::IsValidObjectPath(Path, &Reason))
		{
			AddLayoutValidationError(R, TEXT("INVALID_OBJECT_PATH"), JsonPath, TEXT("Expected a project asset object path."), FString(), Path);
			return nullptr;
		}

		UObject* Object = FSoftObjectPath(Path).TryLoad();

		if (!Object)
		{
			AddLayoutValidationError(R, TEXT("MISSING_RESOURCE"), JsonPath, TEXT("Cannot load the referenced resource."), FString(), Path);
			return nullptr;
		}

		if (!Object->IsA(Class))
		{
			AddLayoutValidationError(R, TEXT("INVALID_RESOURCE_TYPE"), JsonPath, TEXT("Resource has the wrong UE class."), FString(), Path);
			return nullptr;
		}

		return Object;
	}

	void ResourceReferences(const FLayoutValue& Value, const TMap<FString, FString>& Aliases, const FString& Path,
		const FString& Widget, FAutoBlueprintValidationResult& R)
	{
		for (const auto& Pair : Value.Fields)
		{
			const FString P = Path + TEXT(".") + Pair.Key;

			if (Pair.Key == TEXT("resource") && !Aliases.Contains(Pair.Value->String))
			{
				AddLayoutValidationError(R, TEXT("MISSING_RESOURCE"), P, TEXT("Unknown resource alias: ") + Pair.Value->String, Widget);
			}
			else if (Pair.Key == TEXT("resource")
				&& !MatchesResourceUse(Aliases.FindChecked(Pair.Value->String), FString(), EResourceUse::Texture))
			{
				AddLayoutValidationError(R, TEXT("INVALID_RESOURCE_TYPE"), P, TEXT("This field requires a Texture2D."), Widget);
			}
			else if (Pair.Key == TEXT("font"))
			{
				ExistingAsset(Pair.Value->String, UFont::StaticClass(), P, R);
			}

			ResourceReferences(*Pair.Value, Aliases, P, Widget, R);
		}
	}

	// Count : total number of nodes of this whole layout.json has.
	// Depth : depth of nested nodes.
	// Convert layout.json node into FLayoutNode including some validations, for example:
	// total number of nodes can not be more than 1024
	// nested nodes can not be more than 32
	// slot setting validation
	// resource references validation
	// duplicated node names?
	FLayoutNode ParseNode(const FObject& O, const FWidgetTypeDescriptor* Parent, const FString& Path, int32 Depth,
		int32& Count, TSet<FName>& Names, const TMap<FString, FString>& Aliases, FAutoBlueprintValidationResult& R)
	{
		FLayoutNode N;

		N.JsonPath = Path;
		N.Name = FName(*O->GetStringField(TEXT("name")));
		N.Type = O->GetStringField(TEXT("type"));
		N.bIsVariable = O->GetBoolField(TEXT("is_variable"));

		if (++Count > 1024 || Depth > 32)
		{
			AddLayoutValidationError(R, TEXT("LAYOUT_LIMIT"), Path, TEXT("At most 1024 nodes and 32 widget levels are supported."), N.Name.ToString());
			return N;
		}

		if (N.Name.IsNone())
		{
			AddLayoutValidationError(R, TEXT("INVALID_VALUE"), Path + TEXT(".name"), TEXT("None is reserved by Unreal."));
		}

		if (Names.Contains(N.Name))
		{
			AddLayoutValidationError(R, TEXT("DUPLICATE_WIDGET_NAME"), Path + TEXT(".name"), TEXT("Names must be unique, ignoring case."), N.Name.ToString());
		}

		Names.Add(N.Name);

		const FWidgetTypeDescriptor* Type = FindWidgetType(N.Type);

		if (!Type)
		{
			AddLayoutValidationError(R, TEXT("UNSUPPORTED_WIDGET"), Path + TEXT(".type"), TEXT("Widget is not registered."));
			return N;
		}

		if (Type->Children == EChildPolicy::NamedSlots)
		{
			const FValue* Values = O->Values.Find(TEXT("instance_properties"));

			if (Values)
			{
				N.InstanceProperties = Convert(*Values);
			}

			N.ClassPath = O->GetStringField(TEXT("class_path"));
		}

		if (Type->Children == EChildPolicy::DataDriven)
		{
			N.EntryClassPath = O->GetStringField(TEXT("entry_class_path"));
		}

		const FObject* Slot = nullptr;

		if (O->TryGetObjectField(TEXT("slot"), Slot))
		{
			N.SlotType = (*Slot)->GetStringField(TEXT("type"));
			N.Slot = Convert(MakeShared<FJsonValueObject>(*Slot));
			if (!Parent || N.SlotType != Parent->ChildSlot)
			{
				AddLayoutValidationError(R, TEXT("INVALID_SLOT"), Path + TEXT(".slot.type"), TEXT("Slot must match the parent container; root cannot have a slot."), N.Name.ToString());
			}

			if (N.SlotType == TEXT("ScaleBox"))
			{
				const TArray<FValue>& Padding = (*Slot)->GetArrayField(TEXT("padding"));

				for (const FValue& Side : Padding)
				{
					if (Side->AsNumber() != 0.0)
					{
						AddLayoutValidationError(R, TEXT("UNSUPPORTED_SLOT_PROPERTY"), Path + TEXT(".slot.padding"),
							TEXT("Native ScaleBox slots have no padding. Use an explicit Border or SizeBox wrapper for spacing."), N.Name.ToString());
						break;
					}
				}
			}

			if ((*Slot)->HasField(TEXT("anchors")))
			{
				FObject A = (*Slot)->GetObjectField(TEXT("anchors"));
				const TArray<FValue>& Offsets = (*Slot)->GetArrayField(TEXT("offsets"));

				for (int32 I = 0; I < 2; ++I)
				{
					if (A->GetArrayField(TEXT("min"))[I]->AsNumber() == A->GetArrayField(TEXT("max"))[I]->AsNumber() && Offsets[I + 2]->AsNumber() < 0)
					{
						AddLayoutValidationError(R, TEXT("INVALID_SLOT"), Path + TEXT(".slot.offsets"), TEXT("Fixed-anchor width and height must be nonnegative."), N.Name.ToString());
					}
				}

				for (int32 I = 0; I < 2; ++I)
				{
					if (A->GetArrayField(TEXT("min"))[I]->AsNumber() > A->GetArrayField(TEXT("max"))[I]->AsNumber())
					{
						AddLayoutValidationError(R, TEXT("INVALID_SLOT"), Path + TEXT(".slot.anchors"), TEXT("Minimum anchor must not exceed maximum."), N.Name.ToString());
					}
				}
			}
		}
		else if (Parent)
		{
			AddLayoutValidationError(R, TEXT("INVALID_SLOT"), Path + TEXT(".slot"), TEXT("Every non-root node requires an explicit slot."), N.Name.ToString());
		}

		const FObject* Props = nullptr;

		if (O->TryGetObjectField(TEXT("properties"), Props))
		{
			N.Properties = Convert(MakeShared<FJsonValueObject>(*Props));
			ResourceReferences(N.Properties, Aliases, Path + TEXT(".properties"), N.Name.ToString(), R);
		}

		const TArray<FValue>* Children = nullptr;

		if (O->TryGetArrayField(TEXT("children"), Children))
		{
			const int32 MaxChildren = Type->Children == EChildPolicy::Leaf ? 0 : Type->Children == EChildPolicy::Single ? 1 : 1024;

			if (Children->Num() > MaxChildren)
			{
				AddLayoutValidationError(R, TEXT("INVALID_CHILD_COUNT"), Path + TEXT(".children"), TEXT("Child policy violated."), N.Name.ToString());
			}

			for (int32 I = 0; I < Children->Num() && Count <= 1024; ++I)
			{
				N.Children.Add(ParseNode((*Children)[I]->AsObject(), Type, FString::Printf(TEXT("%s.children[%d]"), *Path, I), Depth + 1, Count, Names, Aliases, R));
			}
		}

		const TSharedPtr<FLayoutValue>* ActiveIndex = N.Properties.Fields.Find(TEXT("active_index"));

		if (ActiveIndex && (*ActiveIndex)->Number >= N.Children.Num())
		{
			AddLayoutValidationError(R, TEXT("INVALID_VALUE"), Path + TEXT(".properties.active_index"),
				TEXT("The active page index must refer to an existing child (zero-based)."), N.Name.ToString());
		}

		return N;
	}
}

// Read layout.json into a FString Object.
bool ReadLayoutFile(const FString& RelativePath, FString& OutJson, FAutoBlueprintValidationResult& Result)
{
	FString Path;

	OutJson.Reset();
	if ((!ProjectFile(RelativePath, TEXT("UIBlueprintLayouts"), Path)
		&& !ProjectFile(RelativePath, TEXT("Plugins/AutoBlueprint/Examples"), Path))
		|| !RelativePath.EndsWith(TEXT(".json"), ESearchCase::CaseSensitive))
	{
		AddLayoutValidationError(Result, TEXT("INVALID_LAYOUT_PATH"), TEXT("$"), TEXT("Use a relative .json below UIBlueprintLayouts or Plugins/AutoBlueprint/Examples."));
		return false;
	}

	TArray<uint8> Bytes;

	if (!ReadBounded(Path, MaxJsonChars, Bytes))
	{
		AddLayoutValidationError(Result, TEXT("LAYOUT_READ_FAILED"), TEXT("$"), TEXT("Layout is missing, unreadable, or exceeds 1 MiB."));
		return false;
	}

	if (Bytes.Num())
	{
		FFileHelper::BufferToString(OutJson, Bytes.GetData(), Bytes.Num());
	}

	return true;
}

bool ParseLayoutDocument(const FString& Json, TSharedPtr<FJsonObject>& Document, FAutoBlueprintValidationResult& R)
{
	if (Json.Len() > MaxJsonChars || !SafeJson(Json))
	{
		AddLayoutValidationError(R, TEXT("LAYOUT_LIMIT"), TEXT("$"), TEXT("JSON exceeds size or nesting limits."));
		return false;
	}

	// Reject duplicate JSON keys rather than silently accepting the last value.
	const TSharedRef<TJsonReader<>> KeyReader = TJsonReaderFactory<>::Create(Json);
	TArray<TSet<FString>> JsonObjectKeys;
	TArray<FString> JsonPaths;
	TArray<int32> NextIndices;
	TArray<bool> Objects;

	// If object is an "object" -> true : JSON object / false: JSON array
	EJsonNotation Notation;

	// Notion (Type) is JSON

	// Check if exists duplicate JSON keys
	while (KeyReader->ReadNext(Notation))
	{
		const bool bEnd = Notation == EJsonNotation::ObjectEnd || Notation == EJsonNotation::ArrayEnd;

		FString Path = TEXT("$");

		if (!bEnd && !Objects.IsEmpty() && !Objects.Last())
		{
			Path = FString::Printf(TEXT("%s[%d]"), *JsonPaths.Last(), NextIndices.Last()++);
		}

		if (!bEnd && Objects.Num() && Objects.Last())
		{
			const FString Key = KeyReader->GetIdentifier();

			Path = JsonPaths.Last() + TEXT(".") + Key;

			if (JsonObjectKeys.Last().Contains(Key))
			{
				AddLayoutValidationError(R, TEXT("DUPLICATE_JSON_FIELD"), Path, TEXT("Duplicate JSON member: ") + Key);
				return false;
			}

			JsonObjectKeys.Last().Add(Key);
		}

		if (Notation == EJsonNotation::ObjectStart || Notation == EJsonNotation::ArrayStart)
		{
			JsonPaths.Add(MoveTemp(Path));
			NextIndices.Add(0);
			Objects.Add(Notation == EJsonNotation::ObjectStart);
			JsonObjectKeys.AddDefaulted();
		}
		else if (bEnd && Objects.Num())
		{
			JsonPaths.Pop();
			NextIndices.Pop();
			Objects.Pop();
			JsonObjectKeys.Pop();
		}
	}

	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);

	if (!FJsonSerializer::Deserialize(Reader, Document) || !Document.IsValid())
	{
		AddLayoutValidationError(R, TEXT("INVALID_JSON"), TEXT("$"), Reader->GetErrorMessage());
		return false;
	}

	return true;
}

bool ValidateWritebackDocument(const TSharedPtr<FJsonObject>& Document, FAutoBlueprintValidationResult& Result, FLayoutSpec& Exported)
{
	// Validate if this layout.json(Document) obeys the rules in layout.schema.json
	if (!ValidateLayoutStructure(Document, Result))
	{
		return false;
	}

	TMap<FString, FString> Aliases;
	const FObject* Resources = nullptr;

	if (Document->TryGetObjectField(TEXT("resources"), Resources))
	{
		for (const auto& Entry : (*Resources)->Values)
		{
			FLayoutResource Resource;

			Resource.Alias = Entry.Key;
			if (!Entry.Value->AsObject()->TryGetStringField(TEXT("object_path"), Resource.ObjectPath)
				|| Resource.ObjectPath.IsEmpty())
			{
				AddLayoutValidationError(Result, TEXT("INVALID_OBJECT_PATH"), TEXT("$.resources.") + Entry.Key,
					TEXT("Export requires existing project assets."));
				return false;
			}

			const FString Field = TEXT("$.resources.") + Entry.Key + TEXT(".object_path");
			UObject* Existing = ExistingAsset(Resource.ObjectPath, UObject::StaticClass(), Field, Result);

			if (!Existing)
			{
				return false;
			}

			Resource.AssetType = ResourceType(*Existing);

			if (Resource.AssetType.IsEmpty() || !Existing->IsAsset()
				|| (Resource.AssetType.StartsWith(TEXT("Material")) && MaterialDomainName(*Existing).IsEmpty()))
			{
				AddLayoutValidationError(Result, TEXT("INVALID_RESOURCE_TYPE"), Field, TEXT("Unsupported asset."));
				return false;
			}

			Aliases.Add(Entry.Key, Resource.AssetType);
			Exported.Resources.Add(MoveTemp(Resource));
		}
	}

	int32 Count = 0;
	TSet<FName> Names;

	FLayoutNode Root = ParseNode(Document->GetObjectField(TEXT("root")), nullptr, TEXT("$.root"), 1, Count, Names, Aliases, Result);

	if (Result.Diagnostics.IsEmpty())
	{
		Exported.Root = MoveTemp(Root);
		Exported.PackagePath = Document->GetObjectField(TEXT("asset"))->GetStringField(TEXT("package_path"));
		ValidateWidgetClassReferences(Exported, Result);
		InstanceProperties::Validate(Exported.Root, Aliases, Result);
	}

	return Result.Diagnostics.IsEmpty();
}

bool IsWritableLayoutPath(const FString& Relative)
{
	FString Full;

	return Relative.EndsWith(TEXT(".json"), ESearchCase::CaseSensitive)
		&& ProjectFile(Relative, TEXT("UIBlueprintLayouts"), Full);
}

/*
 * Validate several important things in this function:
 * 1. if there are duplicated keys in a single JSON object
 * 2. if this layout.json can generate a new package(means there is no package with same name)
 * 3. validate 'resources' (if needed) for this layout (two resources with same package path? nonexisted object path? unreadable image?)
 * 4. parse nodes of this layout.json
 * 5. validate if this layout.json obeys the rules in layout.schema.json
 */
FAutoBlueprintValidationResult ValidateLayoutJson(const FString& Json, FLayoutSpec& OutLayout)
{
	FAutoBlueprintValidationResult R;
	FObject Document;

	OutLayout = FLayoutSpec();
	if (!ParseLayoutDocument(Json, Document, R) || !ValidateLayoutStructure(Document, R))
	{
		return R;
	}

	FLayoutSpec Layout;

	const TSharedPtr<FJsonObject>& Asset = Document->GetObjectField(TEXT("asset"));

	Layout.PackagePath = Asset->GetStringField(TEXT("package_path"));

	if (Asset->HasField(TEXT("description")))
	{
		Layout.Description = Asset->GetStringField(TEXT("description"));
	}

	if (Asset->HasField(TEXT("tags")))
	{
		TArray<FString> Tags;

		Asset->TryGetStringArrayField(TEXT("tags"), Tags);
		Layout.Tags = MoveTemp(Tags);
	}

	const FObject Design = Document->GetObjectField(TEXT("design"));

	Layout.DesignSize = FVector2D(Design->GetNumberField(TEXT("width")), Design->GetNumberField(TEXT("height")));

	if (NewPackage(Layout.PackagePath, TEXT("$.asset.package_path"), R))
	{
		R.PlannedAssetPath = Layout.PackagePath + TEXT(".") + FPackageName::GetLongPackageAssetName(Layout.PackagePath);
	}

	TMap<FString, FString> Aliases;
	TSet<FName> Targets;

	Targets.Add(FName(*Layout.PackagePath));
	const FObject* Resources = nullptr;

	if (Document->TryGetObjectField(TEXT("resources"), Resources))
	{
		TArray<FString> ResourceAliases;

		(*Resources)->Values.GetKeys(ResourceAliases);
		ResourceAliases.Sort();

		for (const FString& Key : ResourceAliases)
		{
			const FObject O = (*Resources)->GetObjectField(Key);
			const FString P = TEXT("$.resources.") + Key;

			FLayoutResource Resource;

			Resource.Alias = Key;

			if (O->TryGetStringField(TEXT("object_path"), Resource.ObjectPath))
			{
				// imported resources
				if (UObject* Existing = ExistingAsset(Resource.ObjectPath, UObject::StaticClass(), P + TEXT(".object_path"), R))
				{
					Resource.AssetType = ResourceType(*Existing);

					if (Resource.AssetType.IsEmpty() || !Existing->IsAsset()
						|| (Resource.AssetType.StartsWith(TEXT("Material")) && MaterialDomainName(*Existing).IsEmpty()))
					{
						AddLayoutValidationError(R, TEXT("INVALID_RESOURCE_TYPE"), P + TEXT(".object_path"),
							TEXT("Expected a texture, material, material instance or string table asset."), FString(), Resource.ObjectPath);
					}
				}
			}
			else
			{
				// unimported resources
				Resource.SourceFile = O->GetStringField(TEXT("source_file"));
				Resource.PackagePath = O->GetStringField(TEXT("package_path"));

				// Reject resource package targets that conflict with the Widget or another resource.
				if (Targets.Contains(FName(*Resource.PackagePath)))
				{
					AddLayoutValidationError(R, TEXT("DUPLICATE_PACKAGE_TARGET"), P + TEXT(".package_path"), TEXT("Resource and Widget package targets must be distinct."), FString(), Resource.PackagePath);
				}

				Targets.Add(FName(*Resource.PackagePath));

				const bool bNew = NewPackage(Resource.PackagePath, P + TEXT(".package_path"), R);
				FString Full;
				TArray<uint8> Bytes;

				if (ReadValidatedSourceImage(Resource.SourceFile, P + TEXT(".source_file"), Full, Bytes, R) && bNew)
				{
					R.PlannedImports.Add(Resource.PackagePath);
				}
			}

			Aliases.Add(Key, Resource.AssetType);
			Layout.Resources.Add(MoveTemp(Resource));
		}
	}

	int32 Count = 0;
	TSet<FName> Names;

	Layout.Root = ParseNode(Document->GetObjectField(TEXT("root")), nullptr, TEXT("$.root"), 1, Count, Names, Aliases, R);
	if (R.Diagnostics.IsEmpty())
	{
		ValidateWidgetClassReferences(Layout, R);
		InstanceProperties::Validate(Layout.Root, Aliases, R);
	}

	R.bValid = R.Diagnostics.IsEmpty();

	if (R.bValid)
	{
		OutLayout = MoveTemp(Layout);
	}

	return R;
}

bool ReadValidatedSourceImage(const FString& RelativePath, const FString& JsonPath, FString& Full,
	TArray<uint8>& Bytes, FAutoBlueprintValidationResult& Result)
{
	const FString Extension = FPaths::GetExtension(RelativePath).ToLower();

	Bytes.Reset();
	if (!ProjectFile(RelativePath, TEXT("Content/UI"), Full)
		|| (Extension != TEXT("png") && Extension != TEXT("jpg") && Extension != TEXT("jpeg")))
	{
		AddLayoutValidationError(Result, TEXT("INVALID_SOURCE_PATH"), JsonPath, TEXT("Expected PNG/JPG below Content/UI."));
		return false;
	}
	if (!ReadBounded(Full, 32 * 1024 * 1024, Bytes) || Bytes.IsEmpty())
	{
		AddLayoutValidationError(Result, TEXT("MISSING_RESOURCE"), JsonPath, TEXT("Image missing, unreadable, empty, or exceeds 32 MiB."));
		return false;
	}

	const ANSICHAR* Lfs = "version https://git-lfs.github.com/spec/v1";

	if (Bytes.Num() >= FCStringAnsi::Strlen(Lfs) && FMemory::Memcmp(Bytes.GetData(), Lfs, FCStringAnsi::Strlen(Lfs)) == 0)
	{
		AddLayoutValidationError(Result, TEXT("LFS_SOURCE_NOT_MATERIALIZED"), JsonPath, TEXT("Download the Git LFS image first."));
		return false;
	}

	IImageWrapperModule& Images = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const EImageFormat Format = Images.DetectImageFormat(Bytes.GetData(), Bytes.Num());
	TSharedPtr<IImageWrapper> Image;
	TArray64<uint8> Pixels;

	if (Format == EImageFormat::PNG || Format == EImageFormat::JPEG)
	{
		Image = Images.CreateImageWrapper(Format);
	}
	if (!Image.IsValid() || !Image->SetCompressed(Bytes.GetData(), Bytes.Num())
		|| Image->GetWidth() <= 0 || Image->GetHeight() <= 0
		|| static_cast<int64>(Image->GetWidth()) * Image->GetHeight() > 16 * 1024 * 1024
		|| !Image->GetRaw(ERGBFormat::BGRA, 8, Pixels))
	{
		AddLayoutValidationError(Result, TEXT("INVALID_IMAGE"), JsonPath, TEXT("Image cannot be decoded or exceeds 16 megapixels."));
		return false;
	}

	return true;
}

}
