#include "AssetIndex/IndexTypes.h"

#include "AssetIndex/IndexDefaults.h"
#include "AutoBlueprintLog.h"
#include "AutoBlueprintText.h"
#include "Dom/JsonObject.h"
#include "Engine/UserDefinedStruct.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/UnrealType.h"
#include "Widgets/InstanceProperties/InstanceProperties.h"
#include "Widgets/InstanceProperties/PropertyTypes.h"

namespace AutoBlueprint::AssetIndex
{
	using FIndexValue = TSharedPtr<FJsonValue>;

	static bool IndexMember(const FProperty& Member)
	{
		return Member.HasAnyPropertyFlags(CPF_Edit)
			&& !Member.HasAnyPropertyFlags(CPF_EditConst | CPF_DisableEditOnInstance | CPF_BlueprintReadOnly
				| CPF_Transient | CPF_Deprecated | CPF_EditorOnly | CPF_InstancedReference)
			&& !Member.HasMetaData(TEXT("BindWidget")) && !Member.HasMetaData(TEXT("BindWidgetOptional"));
	}

	struct FIndexReflection
	{
		FIndexTypes& Types;
		FString BrushError;
		int32 Remaining = 100000;

		bool DescribeProperty(const FProperty& Property, FJsonObject& Field, int32 Depth)
		{
			if (Depth > 16 || --Remaining < 0)
			{
				return false;
			}

			FString Extended;
			const FString Type = Property.GetCPPType(&Extended);

			using InstanceProperties::EKind;
			const EKind Kind = InstanceProperties::KindOf(Property);

			Field.SetStringField(TEXT("type"), Type + Extended);
			Field.SetBoolField(TEXT("assignable"), InstanceProperties::CanAssign(Kind));

			if (Kind == EKind::Enum)
			{
				InstanceProperties::CollectEnumValues(Property, Field);
			}

			auto Child = [&](const TCHAR* Key, const FProperty& Inner)
			{
				auto Description = MakeShared<FJsonObject>();

				Field.SetObjectField(Key, Description);
				return DescribeProperty(Inner, *Description, Depth + 1);
			};

			if (Kind == EKind::Array)
			{
				const auto* Array = CastFieldChecked<FArrayProperty>(&Property);

				Field.SetStringField(TEXT("kind"), TEXT("array"));
				return Child(TEXT("element"), *Array->Inner);
			}

			if (Kind == EKind::Set)
			{
				const auto* Set = CastFieldChecked<FSetProperty>(&Property);

				Field.SetStringField(TEXT("kind"), TEXT("set"));
				return Child(TEXT("element"), *Set->ElementProp);
			}

			if (Kind == EKind::Map)
			{
				const auto* Map = CastFieldChecked<FMapProperty>(&Property);

				Field.SetStringField(TEXT("kind"), TEXT("map"));
				return Child(TEXT("key"), *Map->KeyProp) && Child(TEXT("value"), *Map->ValueProp);
			}

			if (Kind == EKind::Class)
			{
				const auto* Class = CastFieldChecked<FClassProperty>(&Property);

				Field.SetStringField(TEXT("kind"), TEXT("class"));
				Field.SetStringField(TEXT("base_class"), Class->MetaClass->GetPathName());
				Field.SetBoolField(TEXT("allow_abstract"), Property.GetBoolMetaData(TEXT("AllowAbstract")));
				return true;
			}

			if (Kind != EKind::Struct)
			{
				return true;
			}

			const auto* Struct = CastFieldChecked<FStructProperty>(&Property);
			const FString Path = Struct->Struct->GetPathName();

			if (const auto* UserStruct = Cast<UUserDefinedStruct>(Struct->Struct))
			{
				const UPackage* Package = Struct->Struct->GetOutermost();

				if (UserStruct->Status != UDSS_UpToDate || Package->IsDirty()
					|| !FPackageName::DoesPackageExist(Package->GetName())
					|| Struct->Struct->HasAnyFlags(RF_Transient))
				{
					UE_LOG(LogAutoBlueprint, Warning, TEXT("%s %s"), *Path, Ui(
						TEXT("Unsaved or invalid structure. Compile, save and rebuild the asset index."),
						TEXT("结构体尚未保存或编译无效，请编译、保存后重建资产索引。")));
					return false;
				}
			}

			Field.SetStringField(TEXT("kind"), TEXT("struct"));
			Field.SetStringField(TEXT("type_ref"), Path);

			if (Types.Contains(Path))
			{
				return true;
			}

			auto Definition = MakeShared<FJsonObject>();
			auto Members = MakeShared<FJsonObject>();

			Definition->SetStringField(TEXT("kind"), TEXT("struct"));
			Definition->SetStringField(TEXT("name"), Type + Extended);
			Definition->SetObjectField(TEXT("members"), Members);
			Types.Add(Path, MakeShared<FJsonValueObject>(Definition));

			TSet<FString> Names;

			for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It)
			{
				if (!IndexMember(**It))
				{
					continue;
				}

				const FString Name = It->GetAuthoredName();
				auto Member = MakeShared<FJsonObject>();

				if (Name.IsEmpty() || Names.Contains(Name.ToLower()) || !DescribeProperty(**It, *Member, Depth + 1))
				{
					UE_LOG(LogAutoBlueprint, Warning, TEXT("Invalid index member / 索引成员无效 %s.%s"), *Path, *Name);
					return false;
				}

				Names.Add(Name.ToLower());
				Members->SetObjectField(Name, Member);
			}

			Members->Values.KeySort([](const FString& A, const FString& B) { return A < B; });
			return true;
		}

		// Defaults belong to this component, never to its shared type definition.
		FIndexValue CollectDefaultValue(const FProperty& Property, const void* Address, int32 Depth, const FString& Path)
		{
			if (Depth > 16 || --Remaining < 0 || Property.ArrayDim != 1)
			{
				return nullptr;
			}

			using InstanceProperties::EKind;
			const EKind Kind = InstanceProperties::KindOf(Property);

			if (Kind == EKind::Struct)
			{
				const auto* Struct = CastFieldChecked<FStructProperty>(&Property);

				// Engine structs may have state that cannot be reconstructed from editable fields.
				if (!InstanceProperties::IsProjectType(*Struct->Struct))
				{
					return nullptr;
				}

				auto Result = MakeShared<FJsonObject>();

				for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It)
				{
					if (!IndexMember(**It))
					{
						return nullptr;
					}

					const auto Value = CollectDefaultValue(**It, It->ContainerPtrToValuePtr<void>(Address),
						Depth + 1, Path + TEXT(".") + It->GetAuthoredName());

					if (!Value)
					{
						return nullptr;
					}

					Result->SetField(It->GetAuthoredName(), Value);
				}

				if (Result->Values.IsEmpty())
				{
					return nullptr;
				}

				return MakeShared<FJsonValueObject>(Result);
			}

			if (Kind == EKind::Class)
			{
				const auto* Class = CastFieldChecked<FClassProperty>(&Property);
				const UClass* Object = Cast<UClass>(Class->GetObjectPropertyValue(Address));

				if (!Object || !Object->IsChildOf(Class->MetaClass)
					|| (Object->HasAnyClassFlags(CLASS_Abstract) && !Property.GetBoolMetaData(TEXT("AllowAbstract")))
					|| !Object->GetPathName().StartsWith(TEXT("/Script/")))
				{
					return nullptr;
				}

				return MakeShared<FJsonValueString>(Object->GetPathName());
			}

			if (Kind != EKind::Array && Kind != EKind::Set && Kind != EKind::Map)
			{
				const auto Value = InstanceProperties::IndexDefault(Property, Address);

				if (Value && Kind == EKind::Brush)
				{
					FString Detail;

					if (!ValidateIndexBrush(Value, Detail))
					{
						BrushError = Path + Detail;
						return nullptr;
					}
				}

				return Value;
			}

			TArray<FIndexValue> Values;

			if (Kind == EKind::Array)
			{
				const auto* Array = CastFieldChecked<FArrayProperty>(&Property);

				FScriptArrayHelper Items(Array, Address);

				for (int32 I = 0; I < Items.Num(); ++I)
				{
					if (auto Item = CollectDefaultValue(*Array->Inner, Items.GetRawPtr(I),
						Depth + 1, FString::Printf(TEXT("%s[%d]"), *Path, I)))
					{
						Values.Add(Item);
					}
					else
					{
						return nullptr;
					}
				}

				return MakeShared<FJsonValueArray>(Values);
			}

			TMap<FString, FIndexValue> Sorted;
			auto Insert = [&](const FIndexValue& Key, const FIndexValue& Item)
			{
				FString Text;
				auto Writer = TJsonWriterFactory<>::Create(&Text);
				const TArray<FIndexValue> Wrapped = { Key };

				if (!FJsonSerializer::Serialize(Wrapped, Writer) || Sorted.Contains(Text))
				{
					return false;
				}

				Sorted.Add(Text, Item);
				return true;
			};

			if (Kind == EKind::Set)
			{
				const auto* Set = CastFieldChecked<FSetProperty>(&Property);

				FScriptSetHelper Items(Set, Address);

				for (int32 I = 0; I < Items.GetMaxIndex(); ++I)
				{
					if (Items.IsValidIndex(I))
					{
						auto Item = CollectDefaultValue(*Set->ElementProp, Items.GetElementPtr(I),
							Depth + 1, FString::Printf(TEXT("%s[%d]"), *Path, I));

						if (!Item || !Insert(Item, Item))
						{
							return nullptr;
						}
					}
				}
			}
			else if (Kind == EKind::Map)
			{
				const auto* Map = CastFieldChecked<FMapProperty>(&Property);

				FScriptMapHelper Items(Map, Address);

				for (int32 I = 0; I < Items.GetMaxIndex(); ++I)
				{
					if (!Items.IsValidIndex(I))
					{
						continue;
					}

					auto Key = CollectDefaultValue(*Map->KeyProp, Items.GetKeyPtr(I),
						Depth + 1, FString::Printf(TEXT("%s[%d].key"), *Path, I));
					auto Value = CollectDefaultValue(*Map->ValueProp, Items.GetValuePtr(I),
						Depth + 1, FString::Printf(TEXT("%s[%d].value"), *Path, I));
					auto Pair = MakeShared<FJsonObject>();

					if (!Key || !Value)
					{
						return nullptr;
					}

					Pair->SetField(TEXT("key"), Key);
					Pair->SetField(TEXT("value"), Value);

					if (!Insert(Key, MakeShared<FJsonValueObject>(Pair)))
					{
						return nullptr;
					}
				}
			}
			else
			{
				return nullptr;
			}

			Sorted.KeySort([](const FString& A, const FString& B) { return A < B; });
			Sorted.GenerateValueArray(Values);
			return MakeShared<FJsonValueArray>(Values);
		}
	};

	bool DescribeIndexField(const FProperty& Property, const void* Value, FJsonObject& Field, FIndexTypes& Types,
		const FString& AssetPath)
	{
		FIndexReflection Reflection{ Types, {} };

		if (!Reflection.DescribeProperty(Property, Field, 1))
		{
			return false;
		}

		if (Field.HasField(TEXT("kind")))
		{
			if (auto Defaults = Reflection.CollectDefaultValue(Property, Value, 1, Property.GetName()))
			{
				Field.SetField(TEXT("defaults"), Defaults);
			}
			else if (!Reflection.BrushError.IsEmpty())
			{
				// Stop at the first invalid element and warn once for this top-level property.
				UE_LOG(LogAutoBlueprint, Warning, TEXT("%s %s. %s %s.defaults"),
					*AssetPath, *Reflection.BrushError, Ui(TEXT("Omitted"), TEXT("已省略")), *Property.GetName());
			}
		}

		return true;
	}
}
