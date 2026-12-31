#include "AssetIndex/WidgetIndex.h"

#include "AssetIndex/AutoBlueprintIndexSettings.h"
#include "AssetIndex/ComponentMetadata.h"
#include "AssetIndex/IndexTypes.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Widget.h"
#include "Dom/JsonObject.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "UObject/EnumProperty.h"
#include "UObject/Package.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"
#include "Widgets/InstanceProperties/InstanceProperties.h"
#include "WidgetBlueprint.h"
#include "Writeback/LayoutExport.h"

namespace AutoBlueprint::AssetIndex
{
	FString PreviewPath(const FString& ObjectPath)
	{
		const FString Package = FPackageName::ObjectPathToPackageName(ObjectPath);

		// Match the package hierarchy below /Game/ so same-name assets never share a PNG.
		return TEXT("UIBlueprintResources/Previews/") + Package.RightChop(UE_ARRAY_COUNT(TEXT("/Game/")) - 1) + TEXT(".png");
	}

	static bool StringArray(const FJsonObject& Object, const TCHAR* Field)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;

		if (!Object.TryGetArrayField(Field, Values))
		{
			return false;
		}

		for (const auto& Value : *Values)
		{
			if (Value->Type != EJson::String)
			{
				return false;
			}
		}

		return true;
	}

	bool ValidProperty(const TSharedPtr<FJsonValue>& Value)
	{
		if (Value->Type != EJson::Object)
		{
			return false;
		}

		const auto& Property = Value->AsObject();

		for (const auto& Field : Property->Values)
		{
			if (Field.Key == TEXT("assignable") && Field.Value->Type == EJson::Boolean)
			{
				continue;
			}

			if (Field.Key == TEXT("enum_values") && Field.Value->Type == EJson::Array
				&& Property->HasTypedField<EJson::Boolean>(TEXT("assignable")) && Property->GetBoolField(TEXT("assignable")))
			{
				TSet<FString> Names;

				for (const auto& Choice : Field.Value->AsArray())
				{
					if (Choice->Type != EJson::Object || Choice->AsObject()->Values.Num() != 2
						|| !Choice->AsObject()->HasTypedField<EJson::String>(TEXT("name"))
						|| !Choice->AsObject()->HasTypedField<EJson::String>(TEXT("display_name")))
					{
						return false;
					}

					const FString Name = Choice->AsObject()->GetStringField(TEXT("name"));

					if (Name.IsEmpty() || Names.Contains(Name))
					{
						return false;
					}

					Names.Add(Name);
				}

				continue;
			}

			if (Field.Value->Type != EJson::String || (Field.Key != TEXT("type") && Field.Key != TEXT("declaring_class")
				&& Field.Key != TEXT("category") && Field.Key != TEXT("tooltip") && Field.Key != TEXT("default_value")))
			{
				return false;
			}
		}

		return Property->HasField(TEXT("type")) && Property->HasField(TEXT("declaring_class"));
	}

	bool ValidWidgetProperties(const FString& ObjectPath, const FIndexRecord& Record, bool bV3)
	{
		const FJsonObject& Props = *Record.Properties;

		if (!Props.HasTypedField<EJson::String>(TEXT("class_path"))
			|| !Props.GetStringField(TEXT("class_path")).Equals(ObjectPath + TEXT("_C"), ESearchCase::CaseSensitive))
		{
			return false;
		}

		int32 Count = 1;

		if (Props.HasField(TEXT("description")))
		{
			if (!Props.HasTypedField<EJson::String>(TEXT("description")))
			{
				return false;
			}

			++Count;
		}

		for (const TCHAR* Field : { TEXT("tags"), TEXT("named_slots") })
		{
			if (Props.HasField(Field))
			{
				if (!StringArray(Props, Field))
				{
					return false;
				}

				++Count;
			}
		}

		if (Props.HasField(TEXT("preview_file")))
		{
			if (!Record.bReusable || !Props.HasTypedField<EJson::String>(TEXT("preview_file"))
				|| !Props.GetStringField(TEXT("preview_file")).Equals(PreviewPath(ObjectPath), ESearchCase::CaseSensitive))
			{
				return false;
			}

			++Count;
		}

		if (Props.HasField(TEXT("design_size")))
		{
			const TSharedPtr<FJsonObject>* Size = nullptr;

			if (!Props.TryGetObjectField(TEXT("design_size"), Size) || (*Size)->Values.Num() != 2)
			{
				return false;
			}

			for (const TCHAR* Field : { TEXT("width"), TEXT("height") })
			{
				if (!(*Size)->HasTypedField<EJson::Number>(Field) || !((*Size)->GetNumberField(Field) > 0)
					|| (*Size)->GetNumberField(Field) > 16384)
				{
					return false;
				}
			}

			++Count;
		}

		if (Props.HasField(TEXT("exposed_properties")))
		{
			const TSharedPtr<FJsonObject>* Fields = nullptr;

			if (!Props.TryGetObjectField(TEXT("exposed_properties"), Fields))
			{
				return false;
			}

			for (const auto& Pair : (*Fields)->Values)
			{
				if (Pair.Key.IsEmpty() || (bV3 ? Pair.Value->Type != EJson::Object : !ValidProperty(Pair.Value)))
				{
					return false;
				}
			}

			++Count;
		}

		return Count == Props.Values.Num();
	}

	static TSharedPtr<FJsonObject> CollectExposedProperties(UUserWidget& Defaults, FIndexTypes& Types,
		const FString& AssetPath)
	{
		const auto Fields = MakeShared<FJsonObject>();

		for (TFieldIterator<FProperty> It(Defaults.GetClass()); It; ++It)
		{
			const FProperty& Property = **It;
			const UClass* Owner = Property.GetOwnerClass();

			if (!InstanceProperties::CanBeExposed(Property))
			{
				continue;
			}

			const auto Field = MakeShared<FJsonObject>();

			Field->SetStringField(TEXT("declaring_class"), Owner->GetPathName());
			Field->SetStringField(TEXT("category"), Property.GetMetaData(TEXT("Category")));
			Field->SetStringField(TEXT("tooltip"), Property.GetMetaData(TEXT("ToolTip")));

			// Avoid exporting object addresses, transient references and unordered container dumps.
			if (Property.ArrayDim == 1 && (Property.IsA<FNumericProperty>() || Property.IsA<FBoolProperty>()
				|| Property.IsA<FEnumProperty>() || Property.IsA<FStrProperty>() || Property.IsA<FNameProperty>()
				|| Property.IsA<FTextProperty>()))
			{
				FString Value;

				Property.ExportText_InContainer(0, Value, &Defaults, nullptr, &Defaults, PPF_None);
				Field->SetStringField(TEXT("default_value"), Value);
			}

			if (!DescribeIndexField(Property, Property.ContainerPtrToValuePtr<void>(&Defaults), *Field, Types, AssetPath))
			{
				return nullptr;
			}

			Fields->SetObjectField(Property.GetName(), Field);
		}

		Fields->Values.KeySort([](const FString& A, const FString& B)
		{
			return A < B;
		});

		return Fields;
	}

	static void SetStrings(FJsonObject& Object, const TCHAR* Key, const TArray<FString>& Strings)
	{
		TArray<TSharedPtr<FJsonValue>> Values;

		for (const FString& Value : Strings)
		{
			Values.Add(MakeShared<FJsonValueString>(Value));
		}

		Object.SetArrayField(Key, Values);
	}

	bool DescribeWidget(UWidgetBlueprint& Blueprint, FIndexRecord& Record)
	{
		UWidgetBlueprintGeneratedClass* Class = Cast<UWidgetBlueprintGeneratedClass>(Blueprint.GeneratedClass);
		FComponentMetadata Info;

		if (!Class || Class->ClassGeneratedBy != &Blueprint || !Class->IsChildOf(UUserWidget::StaticClass())
			|| !Class->GetPathName().Equals(Blueprint.GetPathName() + TEXT("_C"), ESearchCase::CaseSensitive)
			|| !ReadComponentMetadata(Blueprint, Info))
		{
			return false;
		}

		const auto Props = MakeShared<FJsonObject>();

		Record.Types.Reset();
		Record.Type = TEXT("WidgetBlueprint");
		Record.Properties = Props;
		Record.bReusable = Info.bReusable;
		Props->SetStringField(TEXT("class_path"), Class->GetPathName());
		Props->SetStringField(TEXT("description"), Info.Description);
		SetStrings(*Props, TEXT("tags"), Info.Tags);

		if (Info.bReusable)
		{
			UUserWidget* Defaults = Class->GetDefaultObject<UUserWidget>();
			const FVector2D Size = CustomLayoutSize(Blueprint);
			TArray<FName> Names;
			TArray<FString> Slots;

			if (!Defaults)
			{
				return false;
			}

			if (!Size.IsZero())
			{
				const auto Design = MakeShared<FJsonObject>();

				Design->SetNumberField(TEXT("width"), Size.X);
				Design->SetNumberField(TEXT("height"), Size.Y);
				Props->SetObjectField(TEXT("design_size"), Design);
			}

			Defaults->GetSlotNames(Names);

			for (FName Name : Names)
			{
				Slots.AddUnique(Name.ToString());
			}

			Slots.Sort(); // Keep the index from reporting changes when only the slot enumeration order changes.
			SetStrings(*Props, TEXT("named_slots"), Slots);
			const auto Fields = CollectExposedProperties(*Defaults, Record.Types, Blueprint.GetPathName());

			if (!Fields)
			{
				return false;
			}

			Props->SetObjectField(TEXT("exposed_properties"), Fields);

			const FString Preview = PreviewPath(Blueprint.GetPathName());

			if (FPaths::FileExists(FPaths::ProjectDir() / Preview))
			{
				Props->SetStringField(TEXT("preview_file"), Preview);
			}
		}

		return true;
	}

	bool ScanWidgets(const FScope& Scope, FRecords& Found, TArray<FString>& Unreadable)
	{
		FARFilter Filter;
		TArray<FAssetData> Assets;
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();

		for (const FString& Directory : Scope.Include)
		{
			Filter.PackagePaths.Add(FName(*Directory.LeftChop(1)));
		}

		Filter.bRecursivePaths = true;
		Filter.bIncludeOnlyOnDiskAssets = true;
		Filter.bRecursiveClasses = true;
		Filter.ClassPaths.Add(UWidgetBlueprint::StaticClass()->GetClassPathName());

		if (Registry.IsLoadingAssets() || !Registry.GetAssets(Filter, Assets))
		{
			return false;
		}

		for (const FAssetData& Asset : Assets)
		{
			const FString Path = Asset.GetObjectPathString();

			if (!Scope.Contains(Path))
			{
				continue;
			}

			// Arbitrary package metadata is not an Asset Registry tag. Never use unsaved edits in a rebuild.
			UWidgetBlueprint* Blueprint = FPackageName::DoesPackageExist(Asset.PackageName.ToString())
				? Cast<UWidgetBlueprint>(Asset.GetAsset()) : nullptr;
			FIndexRecord Record;

			if (!Blueprint || Blueprint->GetOutermost()->IsDirty() || Blueprint->GetPathName() != Path
				|| !DescribeWidget(*Blueprint, Record))
			{
				Unreadable.Add(Path);
				continue;
			}

			Found.Add(Path, MoveTemp(Record));
		}

		return true;
	}
}
