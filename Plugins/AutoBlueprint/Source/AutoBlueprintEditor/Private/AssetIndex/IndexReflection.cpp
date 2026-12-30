#include "AssetIndex/IndexTypes.h"

#include "AutoBlueprintLog.h"
#include "Dom/JsonObject.h"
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
		int32 Remaining = 100000;

		bool Describe(const FProperty& Property, FJsonObject& Field, int32 Depth)
		{
			if (Depth > 16 || --Remaining < 0)
			{
				return false;
			}

			FString Extended;
			const FString Type = Property.GetCPPType(&Extended);

			Field.SetStringField(TEXT("type"), Type + Extended);
			InstanceProperties::Describe(Property, Field);

			// Keep the actual layout writer as the authority on assignability.
			if (Property.ArrayDim != 1 || Field.GetBoolField(TEXT("assignable")))
			{
				return true;
			}

			auto Child = [&](const TCHAR* Key, const FProperty& Inner)
			{
				auto Description = MakeShared<FJsonObject>();

				Field.SetObjectField(Key, Description);
				return Describe(Inner, *Description, Depth + 1);
			};

			if (const auto* Array = CastField<FArrayProperty>(&Property))
			{
				Field.SetStringField(TEXT("kind"), TEXT("array"));
				return Child(TEXT("element"), *Array->Inner);
			}

			if (const auto* Set = CastField<FSetProperty>(&Property))
			{
				Field.SetStringField(TEXT("kind"), TEXT("set"));
				return Child(TEXT("element"), *Set->ElementProp);
			}

			if (const auto* Map = CastField<FMapProperty>(&Property))
			{
				Field.SetStringField(TEXT("kind"), TEXT("map"));
				return Child(TEXT("key"), *Map->KeyProp) && Child(TEXT("value"), *Map->ValueProp);
			}

			if (const auto* Class = CastField<FClassProperty>(&Property))
			{
				if (Class->MetaClass && Property.HasAnyPropertyFlags(CPF_UObjectWrapper))
				{
					Field.SetStringField(TEXT("kind"), TEXT("class"));
					Field.SetStringField(TEXT("base_class"), Class->MetaClass->GetPathName());
					Field.SetBoolField(TEXT("allow_abstract"), Property.GetBoolMetaData(TEXT("AllowAbstract")));
				}

				return true;
			}

			const auto* Struct = CastField<FStructProperty>(&Property);

			if (!Struct || !Struct->Struct)
			{
				return true;
			}

			const FString Path = Struct->Struct->GetPathName();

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

				if (Name.IsEmpty() || Names.Contains(Name.ToLower()) || !Describe(**It, *Member, Depth + 1))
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
		FIndexValue Default(const FProperty& Property, const void* Address, int32 Depth)
		{
			if (Depth > 16 || --Remaining < 0 || Property.ArrayDim != 1)
			{
				return nullptr;
			}

			if (InstanceProperties::KindOf(Property) != InstanceProperties::EKind::Unsupported)
			{
				return InstanceProperties::IndexDefault(Property, Address);
			}

			if (const auto* Struct = CastField<FStructProperty>(&Property))
			{
				auto Result = MakeShared<FJsonObject>();

				for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It)
				{
					if (IndexMember(**It))
					{
						const auto Value = Default(**It, It->ContainerPtrToValuePtr<void>(Address), Depth + 1);

						if (!Value)
						{
							return nullptr;
						}

						Result->SetField(It->GetAuthoredName(), Value);
					}
				}

				return MakeShared<FJsonValueObject>(Result);
			}

			TArray<FIndexValue> Values;

			if (const auto* Array = CastField<FArrayProperty>(&Property))
			{
				FScriptArrayHelper Items(Array, Address);

				for (int32 I = 0; I < Items.Num(); ++I)
				{
					if (auto Item = Default(*Array->Inner, Items.GetRawPtr(I), Depth + 1))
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

			if (const auto* Set = CastField<FSetProperty>(&Property))
			{
				FScriptSetHelper Items(Set, Address);

				for (int32 I = 0; I < Items.GetMaxIndex(); ++I)
				{
					if (Items.IsValidIndex(I))
					{
						auto Item = Default(*Set->ElementProp, Items.GetElementPtr(I), Depth + 1);

						if (!Item || !Insert(Item, Item))
						{
							return nullptr;
						}
					}
				}
			}
			else if (const auto* Map = CastField<FMapProperty>(&Property))
			{
				FScriptMapHelper Items(Map, Address);

				for (int32 I = 0; I < Items.GetMaxIndex(); ++I)
				{
					if (!Items.IsValidIndex(I))
					{
						continue;
					}

					auto Key = Default(*Map->KeyProp, Items.GetKeyPtr(I), Depth + 1);
					auto Value = Default(*Map->ValueProp, Items.GetValuePtr(I), Depth + 1);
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

	bool DescribeIndexField(const FProperty& Property, const void* Value, FJsonObject& Field, FIndexTypes& Types)
	{
		FIndexReflection Reflection{ Types };

		if (!Reflection.Describe(Property, Field, 1))
		{
			return false;
		}

		if (Field.HasField(TEXT("kind")))
		{
			if (auto Defaults = Reflection.Default(Property, Value, 1))
			{
				Field.SetField(TEXT("defaults"), Defaults);
			}
		}

		return true;
	}
}
