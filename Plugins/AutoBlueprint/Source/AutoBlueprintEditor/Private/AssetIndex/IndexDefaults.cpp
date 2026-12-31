#include "AssetIndex/IndexDefaults.h"

#include "AutoBlueprintText.h"
#include "Dom/JsonObject.h"
#include "Misc/PackageName.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Widgets/InstanceProperties/PropertyTypes.h"

#include <initializer_list>

namespace AutoBlueprint::AssetIndex
{
	bool IsIndexAssetType(const FString& Type)
	{
		for (const TCHAR* Asset : { TEXT("UTexture"), TEXT("UTexture2D"), TEXT("UMaterial"), TEXT("UMaterialInterface"),
			TEXT("UMaterialInstance"), TEXT("UMaterialInstanceConstant") })
		{
			if (Type == FString(Asset) + TEXT("*") || Type == FString(TEXT("TObjectPtr<")) + Asset + TEXT(">"))
			{
				return true;
			}
		}

		return false;
	}

	namespace IndexValues
	{
		using FValue = TSharedPtr<FJsonValue>;

		static FString Json(const FValue& Value)
		{
			const TArray<FValue> Wrapped = { Value };
			FString Out;

			FJsonSerializer::Serialize(Wrapped, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out));
			return Out.Mid(1, Out.Len() - 2);
		}

		static bool Number(const FValue& Value, double Low, double High, bool bInteger = false)
		{
			if (Value->Type != EJson::Number)
			{
				return false;
			}

			const double N = Value->AsNumber();

			return FMath::IsFinite(N) && N >= Low && N <= High && (!bInteger || N == FMath::FloorToDouble(N));
		}

		static bool Vector(const FValue& Value, int32 Count, double Low, double High, bool bBytes = false)
		{
			if (Value->Type != EJson::Array || Value->AsArray().Num() != Count)
			{
				return false;
			}

			for (const auto& Item : Value->AsArray())
			{
				if (!Number(Item, Low, High, bBytes))
				{
					return false;
				}
			}

			return true;
		}

		static bool Choice(const FValue& Value, std::initializer_list<const TCHAR*> Names)
		{
			if (Value->Type == EJson::String)
			{
				for (const TCHAR* Name : Names)
				{
					if (Value->AsString().Equals(Name, ESearchCase::CaseSensitive))
					{
						return true;
					}
				}
			}

			return false;
		}

		static bool SlateColor(const FValue& Value)
		{
			if (Value->Type == EJson::Object)
			{
				const auto& Fields = Value->AsObject()->Values;
				const auto* Specified = Fields.Find(TEXT("specified"));

				return Fields.Num() == 1 && Specified && Vector(*Specified, 4, -MAX_flt, MAX_flt);
			}

			return Vector(Value, 4, 0, 1) || Choice(Value, { TEXT("Foreground"), TEXT("SubduedForeground"), TEXT("UseStyle") });
		}

		static bool Brush(const FValue& Value, FString& Detail, bool bOutline = false)
		{
			if (Value->Type != EJson::Object || Value->AsObject()->Values.IsEmpty())
			{
				return false;
			}

			for (const auto& Pair : Value->AsObject()->Values)
			{
				const FString& Name = Pair.Key;
				const auto& Part = Pair.Value;

				if (bOutline)
				{
					if ((Name == TEXT("color") && SlateColor(Part))
						|| (Name == TEXT("width") && Number(Part, 0, MAX_flt))
						|| (Name == TEXT("corner_radii") && Vector(Part, 4, 0, MAX_flt))
						|| (Name == TEXT("use_brush_transparency") && Part->Type == EJson::Boolean)
						|| (Name == TEXT("rounding_type") && Choice(Part, { TEXT("FixedRadius"), TEXT("HalfHeightRadius") })))
					{
						continue;
					}
				}
				else if (Name == TEXT("outline_settings"))
				{
					if (!Brush(Part, Detail, true))
					{
						Detail = TEXT(".outline_settings") + Detail;
						return false;
					}

					continue;
				}
				else if ((Name == TEXT("resource") && Part->Type == EJson::Null)
					|| (Name == TEXT("image_size") && Vector(Part, 2, 0, MAX_flt))
					|| (Name == TEXT("margin") && Vector(Part, 4, 0, 1))
					|| (Name == TEXT("tint") && SlateColor(Part))
					|| (Name == TEXT("draw_as") && Choice(Part, { TEXT("NoDrawType"), TEXT("Image"), TEXT("Box"), TEXT("Border"), TEXT("RoundedBox") }))
					|| (Name == TEXT("tiling") && Choice(Part, { TEXT("NoTile"), TEXT("Horizontal"), TEXT("Vertical"), TEXT("Both") }))
					|| (Name == TEXT("mirroring") && Choice(Part, { TEXT("NoMirror"), TEXT("Horizontal"), TEXT("Vertical"), TEXT("Both") })))
				{
					continue;
				}

				const TCHAR* Reason = Ui(TEXT("Invalid Brush field"), TEXT("Brush 字段无效"));

				if (!bOutline && Name == TEXT("margin"))
				{
					Reason = Ui(TEXT("Expected four margins between 0 and 1"), TEXT("四个边距均须在 0 到 1 之间"));
				}
				else if ((!bOutline && Name == TEXT("image_size"))
					|| (bOutline && (Name == TEXT("width") || Name == TEXT("corner_radii"))))
				{
					Reason = Ui(TEXT("Expected non-negative finite values"), TEXT("数值必须有限且不小于 0"));
				}

				// Never serialize an arbitrary malformed subtree just to format an error.
				Detail = TEXT(".") + Name;

				if (Part->Type == EJson::Number || Vector(Part, 2, -MAX_flt, MAX_flt)
					|| Vector(Part, 4, -MAX_flt, MAX_flt))
				{
					Detail += TEXT(" = ") + Json(Part);
				}

				Detail += FString(TEXT(" - ")) + Reason;
				return false;
			}

			return true;
		}

		// Only called after validating the fixed-size Brush, Text or vector representation.
		static FString CanonicalValue(const FValue& Value)
		{
			if (Value->Type == EJson::Object)
			{
				const auto& Fields = Value->AsObject()->Values;
				TArray<FString> Keys;
				TArray<FString> Parts;

				Fields.GetKeys(Keys);
				Keys.Sort();

				for (const FString& Key : Keys)
				{
					Parts.Add(Key + TEXT(":") + CanonicalValue(Fields.FindChecked(Key)));
				}

				return TEXT("{") + FString::Join(Parts, TEXT(",")) + TEXT("}");
			}

			return Json(Value);
		}

		static bool Scalar(const FJsonObject& Field, const FValue& Value, FString& Identity)
		{
			FString Type = Field.GetStringField(TEXT("type")).TrimStartAndEnd();
			const bool bText = Value->Type == EJson::String;

			Type.ReplaceInline(TEXT(" "), TEXT(""));

			if (Value->Type == EJson::String && Value->AsString().Len() > 16 * 1024 * 1024)
			{
				return false;
			}

			if (Value->Type != EJson::Array && Value->Type != EJson::Object)
			{
				Identity = Json(Value);
			}

			if (Field.HasField(TEXT("enum_values")))
			{
				for (const auto& Option : Field.GetArrayField(TEXT("enum_values")))
				{
					if (bText && Option->AsObject()->GetStringField(TEXT("name")).Equals(Value->AsString(), ESearchCase::CaseSensitive))
					{
						return true;
					}
				}

				return false;
			}

			if (Type == TEXT("bool"))
			{
				return Value->Type == EJson::Boolean;
			}

			if (Type == TEXT("int32"))
			{
				return Number(Value, MIN_int32, MAX_int32, true);
			}

			if (Type == TEXT("int64"))
			{
				int64 Parsed;

				if (!bText || !InstanceProperties::Decimal(Value->AsString(), Parsed))
				{
					return false;
				}

				Identity = LexToString(Parsed);
				return true;
			}

			if (Type == TEXT("float") || Type == TEXT("double"))
			{
				const double Max = Type == TEXT("float") ? MAX_flt : TNumericLimits<double>::Max();

				if (!Number(Value, -Max, Max))
				{
					return false;
				}

				const double N = Type == TEXT("float") ? double(float(Value->AsNumber())) : Value->AsNumber();

				Identity = N == 0 ? TEXT("0") : FString::Printf(TEXT("%.17g"), N);
				return true;
			}

			if (Type == TEXT("FName"))
			{
				Identity = Identity.ToLower();
				return bText && Value->AsString().Len() < NAME_SIZE;
			}

			if (Type == TEXT("FString"))
			{
				return bText;
			}

			if (Type == TEXT("FText"))
			{
				if (bText || Value->Type != EJson::Object)
				{
					return bText;
				}

				const auto& Text = Value->AsObject();

				return Text->Values.Num() == 3 && Text->HasTypedField<EJson::String>(TEXT("namespace"))
					&& Text->HasTypedField<EJson::String>(TEXT("source")) && Text->HasTypedField<EJson::String>(TEXT("key"))
					&& !Text->GetStringField(TEXT("key")).IsEmpty();
			}

			if (Type == TEXT("FColor"))
			{
				return Vector(Value, 4, 0, 255, true);
			}

			if (Type == TEXT("FMargin") || Type == TEXT("FLinearColor"))
			{
				return Vector(Value, 4, -MAX_flt, MAX_flt);
			}

			if (Type == TEXT("FVector2D"))
			{
				return Vector(Value, 2, -TNumericLimits<double>::Max(), TNumericLimits<double>::Max());
			}

			return Value->Type == EJson::Null && IsIndexAssetType(Type);
		}

		static FString Framed(const FString& Value)
		{
			return LexToString(Value.Len()) + TEXT(":") + Value;
		}
	}

	bool ValidateIndexBrush(const TSharedPtr<FJsonValue>& Value, FString& Detail)
	{
		Detail.Reset();
		return IndexValues::Brush(Value, Detail);
	}

	bool FIndexDefaults::Fail(const FString& Path, const FString& Expected)
	{
		Error = Path + Ui(TEXT(" - Invalid default. Expected "), TEXT(" 默认值无效，预期 ")) + Expected;
		return false;
	}

	bool FIndexDefaults::Check(const FJsonObject& Field, const FString& Path)
	{
		const auto* Default = Field.Values.Find(TEXT("defaults"));

		if (!Default)
		{
			return true;
		}

		const FString Location = Path + TEXT(".defaults");
		FString Identity;

		if (!Visit(Field, *Default, Location, 1, Identity))
		{
			return false;
		}

		const FString Text = IndexValues::Json(*Default);

		BytesLeft -= FTCHARToUTF8(*Text).Length();

		if (BytesLeft < 0)
		{
			return Fail(Location, TEXT("<= 16 MiB"));
		}

		return true;
	}

	bool FIndexDefaults::Visit(const FJsonObject& Field, const TSharedPtr<FJsonValue>& Value,
		const FString& Path, int32 Depth, FString& Identity)
	{
		using IndexValues::Framed;

		if (Depth > 16 || --Remaining < 0)
		{
			return Fail(Path, Ui(TEXT("depth <= 16, values <= 100000"), TEXT("深度不超过 16，值不超过 100000 个")));
		}

		FString Kind;
		const FString Type = Field.GetStringField(TEXT("type"));

		if (!Field.TryGetStringField(TEXT("kind"), Kind))
		{
			if (Type.TrimStartAndEnd() == TEXT("FSlateBrush"))
			{
				FString Detail;

				if (!ValidateIndexBrush(Value, Detail))
				{
					return Fail(Path + Detail, Type);
				}
			}
			else if (!IndexValues::Scalar(Field, Value, Identity))
			{
				return Fail(Path, Type);
			}

			if (Value->Type == EJson::Array || Value->Type == EJson::Object)
			{
				Identity = IndexValues::CanonicalValue(Value);
			}

			return true;
		}

		if (Kind == TEXT("class"))
		{
			if (Value->Type != EJson::String)
			{
				return Fail(Path, Type);
			}

			const FString ClassPath = Value->AsString();

			Identity = ClassPath.ToLower();
			return (ClassPath.StartsWith(TEXT("/Script/"), ESearchCase::CaseSensitive) && ClassPath.Contains(TEXT("."))
				&& ClassPath.Len() < NAME_SIZE && !ClassPath.Mid(8).Contains(TEXT("/"))
				&& !ClassPath.Contains(TEXT(":")) && FPackageName::IsValidObjectPath(ClassPath)) || Fail(Path, Type);
		}

		if (Kind == TEXT("struct"))
		{
			const auto& Definition = Types.FindChecked(Field.GetStringField(TEXT("type_ref")))->AsObject();
			const auto& Members = Definition->GetObjectField(TEXT("members"))->Values;

			if (Value->Type != EJson::Object || Members.IsEmpty())
			{
				return Fail(Path, Type);
			}

			const auto& Values = Value->AsObject()->Values;

			for (const auto& Pair : Values)
			{
				if (!Members.Contains(Pair.Key))
				{
					return Fail(Path + TEXT(".") + Pair.Key, Type);
				}
			}

			for (const auto& Pair : Members)
			{
				const auto* Item = Values.Find(Pair.Key);
				const FString MemberPath = Path + TEXT(".") + Pair.Key;
				FString Part;

				if (!Item)
				{
					return Fail(MemberPath, Pair.Value->AsObject()->GetStringField(TEXT("type")));
				}

				if (!Visit(*Pair.Value->AsObject(), *Item, MemberPath, Depth + 1, Part))
				{
					return false;
				}

				Identity += Framed(Part);
			}

			return true;
		}

		if (Value->Type != EJson::Array)
		{
			return Fail(Path, Type);
		}

		const bool bMap = Kind == TEXT("map");
		const bool bOrdered = Kind == TEXT("array");
		TSet<FString> Seen;
		TArray<FString> Items;
		int32 Index = 0;

		for (const auto& Item : Value->AsArray())
		{
			const FString At = FString::Printf(TEXT("%s[%d]"), *Path, Index++);
			FString Key;
			FString Part;

			if (bMap)
			{
				if (Item->Type != EJson::Object || Item->AsObject()->Values.Num() != 2
					|| !Item->AsObject()->HasField(TEXT("key")) || !Item->AsObject()->HasField(TEXT("value")))
				{
					return Fail(At, TEXT("{key, value}"));
				}

				const auto& Pair = Item->AsObject()->Values;

				if (!Visit(*Field.GetObjectField(TEXT("key")), Pair.FindChecked(TEXT("key")), At + TEXT(".key"), Depth + 1, Key)
					|| !Visit(*Field.GetObjectField(TEXT("value")), Pair.FindChecked(TEXT("value")), At + TEXT(".value"), Depth + 1, Part))
				{
					return false;
				}
			}
			else if (!Visit(*Field.GetObjectField(TEXT("element")), Item, At, Depth + 1, Key))
			{
				return false;
			}

			if (!bOrdered && Seen.Contains(Key))
			{
				return Fail(At, Ui(TEXT("distinct keys or elements"), TEXT("键或集合元素不能重复")));
			}

			if (!bOrdered)
			{
				Seen.Add(Key);
			}

			Items.Add(Framed(Key) + Framed(Part));
		}

		if (!bOrdered)
		{
			Items.Sort();
		}

		Identity = FString::Join(Items, TEXT(""));
		return true;
	}
}
