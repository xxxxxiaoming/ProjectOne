#include "AssetIndex/IndexTypes.h"

#include "AutoBlueprintText.h"
#include "Dom/JsonObject.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"

namespace AutoBlueprint::AssetIndex
{
	static TSharedPtr<FJsonObject> BasicField(const FJsonObject& Source)
	{
		auto Field = MakeShared<FJsonObject>();
		Field->Values = Source.Values;

		for (const TCHAR* Key : { TEXT("kind"), TEXT("type_ref"), TEXT("defaults"), TEXT("element"),
			TEXT("key"), TEXT("value"), TEXT("base_class"), TEXT("allow_abstract") })
		{
			Field->RemoveField(Key);
		}

		return Field;
	}

	// Project only freshly captured descriptions into the previous wire format.
	TSharedPtr<FJsonObject> LegacyProperties(const TSharedPtr<FJsonObject>& Properties)
	{
		const TSharedPtr<FJsonObject>* Fields = nullptr;

		if (!Properties->TryGetObjectField(TEXT("exposed_properties"), Fields))
		{
			return Properties;
		}

		auto Result = MakeShared<FJsonObject>();
		auto Legacy = MakeShared<FJsonObject>();

		Result->Values = Properties->Values;

		for (const auto& Pair : (*Fields)->Values)
		{
			Legacy->SetObjectField(Pair.Key, BasicField(*Pair.Value->AsObject()));
		}

		Result->SetObjectField(TEXT("exposed_properties"), Legacy);
		return Result;
	}

	static bool ValidTypePath(const FString& Path)
	{
		return (Path.StartsWith(TEXT("/Script/"), ESearchCase::CaseSensitive) || Path.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
			&& Path.Contains(TEXT(".")) && !Path.Contains(TEXT(":")) && Path.Len() < NAME_SIZE && FPackageName::IsValidObjectPath(Path);
	}

	struct FIndexTypeReader
	{
		const FIndexTypes& Types;
		FString& Error;
		int32 Remaining = 100000;
		TSet<FString> Active;
		TMap<FString, FString> Paths;

		bool Fail(const FString& Path)
		{
			Error = FString(Ui(TEXT("Invalid index type or expansion limit at "), TEXT("索引类型无效或展开超限，位置 "))) + Path;
			return false;
		}

		bool Visit(const TSharedPtr<FJsonValue>& Value, const FString& Path, int32 Depth, FIndexTypes& Used)
		{
			if (Depth > 16 || --Remaining < 0 || !Value || Value->Type != EJson::Object)
			{
				return Fail(Path);
			}

			const auto& Field = Value->AsObject();
			const auto Basic = BasicField(*Field);
			const int32 Extra = Field->Values.Num() - Basic->Values.Num();
			FString Type;
			FString Kind;

			if (Depth > 1)
			{
				if (Basic->HasField(TEXT("declaring_class")) || Basic->HasField(TEXT("category"))
					|| Basic->HasField(TEXT("tooltip")) || Basic->HasField(TEXT("default_value")))
				{
					return Fail(Path);
				}

				Basic->SetStringField(TEXT("declaring_class"), TEXT(""));
			}

			if (!Field->HasTypedField<EJson::Boolean>(TEXT("assignable")) || !Field->TryGetStringField(TEXT("type"), Type)
				|| Type.IsEmpty() || !ValidProperty(MakeShared<FJsonValueObject>(Basic)))
			{
				return Fail(Path);
			}

			if (!Extra)
			{
				return true;
			}

			const bool bDefaults = Field->HasField(TEXT("defaults"));

			if (!Field->HasTypedField<EJson::String>(TEXT("kind")) || !Field->TryGetStringField(TEXT("kind"), Kind) || Field->HasField(TEXT("enum_values"))
				|| (bDefaults && (Depth != 1 || Field->HasField(TEXT("default_value")))))
			{
				return Fail(Path);
			}

			const int32 Count = Extra - int32(bDefaults);
			FString Ref;

			if (Kind.Equals(TEXT("struct"), ESearchCase::CaseSensitive) && Count == 2 && Field->TryGetStringField(TEXT("type_ref"), Ref))
			{
				const auto* Found = Types.Find(Ref);

				if (Active.Contains(Ref) || !Found || !Paths.FindRef(Ref).Equals(Ref, ESearchCase::CaseSensitive)
					|| !(*Found)->AsObject()->GetStringField(TEXT("name")).Equals(Type, ESearchCase::CaseSensitive))
				{
					return Fail(Path + TEXT(" -> ") + Ref);
				}

				Active.Add(Ref);

				ON_SCOPE_EXIT
				{
					Active.Remove(Ref);
				};

				if (bDefaults && !Field->HasTypedField<EJson::Object>(TEXT("defaults")))
				{
					return Fail(Path + TEXT(".defaults"));
				}

				if (bDefaults)
				{
					for (const auto& Pair : Field->GetObjectField(TEXT("defaults"))->Values)
					{
						if (!(*Found)->AsObject()->GetObjectField(TEXT("members"))->HasField(Pair.Key))
						{
							return Fail(Path + TEXT(".defaults.") + Pair.Key);
						}
					}
				}

				Used.Add(Ref, *Found);

				for (const auto& Pair : (*Found)->AsObject()->GetObjectField(TEXT("members"))->Values)
				{
					if (!Visit(Pair.Value, Path + TEXT(".") + Pair.Key, Depth + 1, Used))
					{
						return false;
					}
				}

				return true;
			}

			if (Kind.Equals(TEXT("class"), ESearchCase::CaseSensitive) && Count == 3
				&& Field->TryGetStringField(TEXT("base_class"), Ref) && ValidTypePath(Ref)
				&& Field->HasTypedField<EJson::Boolean>(TEXT("allow_abstract")))
			{
				return true;
			}

			if (bDefaults && !Field->HasTypedField<EJson::Array>(TEXT("defaults")))
			{
				return Fail(Path + TEXT(".defaults"));
			}

			auto Child = [&](const TCHAR* Name)
			{
				return Visit(Field->Values.FindRef(Name), Path + TEXT(".") + Name, Depth + 1, Used);
			};

			if (Count == 2 && (Kind.Equals(TEXT("array"), ESearchCase::CaseSensitive) || Kind.Equals(TEXT("set"), ESearchCase::CaseSensitive)))
			{
				return Child(TEXT("element"));
			}

			if (Count == 3 && Kind.Equals(TEXT("map"), ESearchCase::CaseSensitive))
			{
				return Child(TEXT("key")) && Child(TEXT("value"));
			}

			return Fail(Path);
		}
	};

	bool ValidateIndexTypes(FRecords& Records, const FIndexTypes& Types, FString& Error)
	{
		FIndexTypeReader Reader{ Types, Error, 100000, {}, {} };

		for (const auto& Pair : Types)
		{
			FString Name;
			FString Kind;
			const TSharedPtr<FJsonObject>* Members = nullptr;

			if (!ValidTypePath(Pair.Key) || Pair.Value->Type != EJson::Object || Pair.Value->AsObject()->Values.Num() != 3
				|| !Pair.Value->AsObject()->HasTypedField<EJson::String>(TEXT("name"))
				|| !Pair.Value->AsObject()->TryGetStringField(TEXT("name"), Name) || Name.IsEmpty()
				|| !Pair.Value->AsObject()->TryGetStringField(TEXT("kind"), Kind) || !Kind.Equals(TEXT("struct"), ESearchCase::CaseSensitive)
				|| !Pair.Value->AsObject()->TryGetObjectField(TEXT("members"), Members) || (*Members)->Values.Contains(FString()))
			{
				return Reader.Fail(Pair.Key);
			}

			Reader.Paths.Add(Pair.Key, Pair.Key);
		}

		for (auto& Pair : Records)
		{
			const TSharedPtr<FJsonObject>* Fields = nullptr;

			if (Pair.Value.Properties && Pair.Value.Properties->TryGetObjectField(TEXT("exposed_properties"), Fields))
			{
				for (const auto& Field : (*Fields)->Values)
				{
					if (!Reader.Visit(Field.Value, Pair.Key + TEXT(".") + Field.Key, 1, Pair.Value.Types))
					{
						return false;
					}
				}
			}
		}

		FIndexTypes Unused;

		for (const auto& Pair : Types)
		{
			for (const auto& Field : Pair.Value->AsObject()->GetObjectField(TEXT("members"))->Values)
			{
				if (!Reader.Visit(Field.Value, Pair.Key + TEXT(".") + Field.Key, 2, Unused))
				{
					return false;
				}
			}
		}

		return true;
	}

	bool GatherIndexTypes(const FRecords& Records, FIndexTypes& Types, FString& Error)
	{
		for (const auto& Record : Records)
		{
			for (const auto& Pair : Record.Value.Types)
			{
				const auto* Existing = Types.Find(Pair.Key);

				if (Existing && !FJsonValue::CompareEqual(**Existing, *Pair.Value))
				{
					Error = FString(Ui(TEXT("Conflicting type. Rebuild the index. "), TEXT("类型定义冲突，请重建索引。"))) + Pair.Key;
					return false;
				}

				Types.Add(Pair.Key, Pair.Value);
			}
		}

		Types.KeySort([](const FString& A, const FString& B) { return A < B; });
		return true;
	}
}
