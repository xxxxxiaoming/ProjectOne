#include "Widgets/AppearanceValues.h"

#include "Assets/ResolvedResources.h"
#include "Assets/ResourceType.h"
#include "AutoBlueprintText.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "Layout/LayoutSpec.h"
#include "Misc/PackageName.h"
#include "Styling/StyleColors.h"
#include "UObject/Package.h"
#include "Writeback/WidgetAppearance.h"

#include <initializer_list>

namespace AutoBlueprint::Appearance
{
	// Use explicit mappings so the JSON protocol is independent of enum ordinals.
	template<class T>
	struct TBrushChoice
	{
		const TCHAR* Name;
		T Value;
	};

	static const TBrushChoice<ESlateBrushDrawType::Type> DrawModes[] = {
		{TEXT("Image"), ESlateBrushDrawType::Image}, {TEXT("NoDrawType"), ESlateBrushDrawType::NoDrawType},
		{TEXT("Box"), ESlateBrushDrawType::Box}, {TEXT("Border"), ESlateBrushDrawType::Border},
		{TEXT("RoundedBox"), ESlateBrushDrawType::RoundedBox}
	};
	static const TBrushChoice<ESlateBrushTileType::Type> TileModes[] = {
		{TEXT("NoTile"), ESlateBrushTileType::NoTile}, {TEXT("Horizontal"), ESlateBrushTileType::Horizontal},
		{TEXT("Vertical"), ESlateBrushTileType::Vertical}, {TEXT("Both"), ESlateBrushTileType::Both}
	};
	static const TBrushChoice<ESlateBrushMirrorType::Type> MirrorModes[] = {
		{TEXT("NoMirror"), ESlateBrushMirrorType::NoMirror}, {TEXT("Horizontal"), ESlateBrushMirrorType::Horizontal},
		{TEXT("Vertical"), ESlateBrushMirrorType::Vertical}, {TEXT("Both"), ESlateBrushMirrorType::Both}
	};
	static const TBrushChoice<ESlateBrushRoundingType::Type> RoundingModes[] = {
		{TEXT("FixedRadius"), ESlateBrushRoundingType::FixedRadius}, {TEXT("HalfHeightRadius"), ESlateBrushRoundingType::HalfHeightRadius}
	};

	template<class T, SIZE_T N, class U>
	static void ReadMode(const FLayoutValue& Value, const TCHAR* Field, const TBrushChoice<T> (&Modes)[N], U& Out)
	{
		if (const auto* Choice = Value.Fields.Find(Field))
		{
			for (const auto& Mode : Modes)
			{
				if ((*Choice)->String == Mode.Name)
				{
					Out = Mode.Value;
					return;
				}
			}
		}
	}

	template<class T, SIZE_T N, class U>
	static bool WriteMode(FJsonObject& Object, const TCHAR* Field, const TBrushChoice<T> (&Modes)[N], U Current)
	{
		for (const auto& Mode : Modes)
		{
			if (Current == Mode.Value)
			{
				Object.SetStringField(Field, Mode.Name);
				return true;
			}
		}

		return false;
	}

	static FSlateColor ReadColor(const FLayoutValue& Value)
	{
		if (Value.Kind == ELayoutValueKind::String)
		{
			if (Value.String == TEXT("UseStyle"))
			{
				return FSlateColor::UseStyle();
			}

			return Value.String == TEXT("Foreground") ? FSlateColor::UseForeground() : FSlateColor::UseSubduedForeground();
		}

		if (const auto* Table = Value.Fields.Find(TEXT("color_table")))
		{
			return FSlateColor(static_cast<EStyleColor>(StaticEnum<EStyleColor>()->GetValueByNameString((*Table)->String)));
		}

		const auto& V = Value.Kind == ELayoutValueKind::Array ? Value.Elements : Value.Fields.FindChecked(TEXT("specified"))->Elements;

		return FSlateColor(FLinearColor(float(V[0].Number), float(V[1].Number), float(V[2].Number), float(V[3].Number)));
	}

	FSlateBrush ReadBrush(const FLayoutValue& Value, const FResolvedResources& Resources, const FSlateBrush& Base, bool bInstance)
	{
		FSlateBrush Result;

		if (bInstance)
		{
			Result = Base;
		}
		else
		{
			Result.DrawAs = ESlateBrushDrawType::Image;
			Result.ImageSize = Base.ImageSize;
			Result.TintColor = FSlateColor(FLinearColor::White);
		}

		if (const auto* Alias = Value.Fields.Find(TEXT("resource")))
		{
			UObject* Asset = (*Alias)->Kind == ELayoutValueKind::Null ? nullptr : Resources.GetAsset((*Alias)->String);

			Result.SetResourceObject(Asset);

			if (!bInstance && !Value.Fields.Contains(TEXT("image_size")))
			{
				if (UTexture2D* Texture = Cast<UTexture2D>(Asset))
				{
					FIntPoint Size(Texture->GetSizeX(), Texture->GetSizeY());

					// NullRHI can leave the texture without platform data.
					if (Size.X <= 0 || Size.Y <= 0)
					{
						Size = Texture->GetImportedSize();
					}

					Result.ImageSize = FVector2D(Size);
				}
			}
		}

		if (const auto* Size = Value.Fields.Find(TEXT("image_size")))
		{
			Result.ImageSize = FVector2D((*Size)->Elements[0].Number, (*Size)->Elements[1].Number);
		}

		ReadMode(Value, TEXT("draw_as"), DrawModes, Result.DrawAs);
		ReadMode(Value, TEXT("tiling"), TileModes, Result.Tiling);
		ReadMode(Value, TEXT("mirroring"), MirrorModes, Result.Mirroring);

		if (const auto* Margin = Value.Fields.Find(TEXT("margin")))
		{
			const auto& V = (*Margin)->Elements;

			Result.Margin = FMargin(float(V[0].Number), float(V[1].Number), float(V[2].Number), float(V[3].Number));
		}

		if (const auto* Tint = Value.Fields.Find(TEXT("tint")))
		{
			Result.TintColor = ReadColor(**Tint);
		}

		if (const auto* Settings = Value.Fields.Find(TEXT("outline_settings")))
		{
			const auto& Fields = (*Settings)->Fields;
			auto& Outline = Result.OutlineSettings;

			ReadMode(**Settings, TEXT("rounding_type"), RoundingModes, Outline.RoundingType);

			if (const auto* Radii = Fields.Find(TEXT("corner_radii")))
			{
				const auto& V = (*Radii)->Elements;

				Outline.CornerRadii = FVector4(V[0].Number, V[1].Number, V[2].Number, V[3].Number);
			}

			if (const auto* Width = Fields.Find(TEXT("width")))
			{
				Outline.Width = float((*Width)->Number);
			}

			if (const auto* Color = Fields.Find(TEXT("color")))
			{
				Outline.Color = ReadColor(**Color);
			}

			if (const auto* Alpha = Fields.Find(TEXT("use_brush_transparency")))
			{
				Outline.bUseBrushTransparency = (*Alpha)->bBoolean;
			}
		}

		return Result;
	}

	static bool WriteNumbers(FJsonObject& Object, const TCHAR* Name, std::initializer_list<double> Values)
	{
		TArray<TSharedPtr<FJsonValue>> Array;

		for (double Value : Values)
		{
			if (!FMath::IsFinite(Value))
			{
				return false;
			}

			Array.Add(MakeShared<FJsonValueNumber>(Value));
		}

		Object.SetArrayField(Name, Array);
		return true;
	}

	// UE 5.3.2 includes the inactive SpecifiedColor in operator==, even for
	// table references. Normalize that field on copies only. The private table
	// identity stays inside Slate and is compared by its public operator==.
	struct FBrushColorIdentity final : FSlateColor
	{
		explicit FBrushColorIdentity(const FSlateColor& InColor)
			: FSlateColor(InColor)
		{
			if (ColorUseRule == ESlateColorStylingMode::UseColor_ColorTable)
			{
				SpecifiedColor = FLinearColor::Transparent;
			}
		}

		ESlateColorStylingMode Rule() const
		{
			return ColorUseRule;
		}

		bool FindTableName(FString& OutName) const
		{
			const UEnum* Colors = StaticEnum<EStyleColor>();

			for (int32 Index = 0; Index < Colors->NumEnums(); ++Index)
			{
				const int64 Value = Colors->GetValueByIndex(Index);

				if (Value < 0 || Value >= int64(EStyleColor::MAX))
				{
					continue;
				}

				const FSlateColor Candidate(static_cast<EStyleColor>(Value));

				if (*this == FBrushColorIdentity(Candidate))
				{
					OutName = Colors->GetNameStringByIndex(Index);
					return !OutName.IsEmpty();
				}
			}

			return false;
		}
	};

	static bool SameColor(const FSlateColor& Left, const FSlateColor& Right)
	{
		const FBrushColorIdentity A(Left);
		const FBrushColorIdentity B(Right);

		if (A.Rule() != B.Rule())
		{
			return false;
		}

		switch (A.Rule())
		{
		case ESlateColorStylingMode::UseColor_Specified:
			return A.GetSpecifiedColor() == B.GetSpecifiedColor();
		case ESlateColorStylingMode::UseColor_ColorTable:
		{
			FString TableName;

			return A == B && A.FindTableName(TableName);
		}
		case ESlateColorStylingMode::UseColor_Foreground:
		case ESlateColorStylingMode::UseColor_Foreground_Subdued:
		case ESlateColorStylingMode::UseColor_UseStyle:
			return true;
		default:
			return false;
		}
	}

	bool IsFixedColor(const FSlateColor& Color)
	{
		return FBrushColorIdentity(Color).Rule() == ESlateColorStylingMode::UseColor_Specified;
	}

	static bool WriteColor(FJsonObject& Object, const TCHAR* Name, const FSlateColor& Color)
	{
		const FBrushColorIdentity Identity(Color);

		switch (Identity.Rule())
		{
		case ESlateColorStylingMode::UseColor_Foreground:
			Object.SetStringField(Name, TEXT("Foreground"));
			return true;
		case ESlateColorStylingMode::UseColor_Foreground_Subdued:
			Object.SetStringField(Name, TEXT("SubduedForeground"));
			return true;
		case ESlateColorStylingMode::UseColor_UseStyle:
			Object.SetStringField(Name, TEXT("UseStyle"));
			return true;
		case ESlateColorStylingMode::UseColor_ColorTable:
		{
			FString TableName;

			if (!Identity.FindTableName(TableName))
			{
				return false;
			}

			const auto Encoded = MakeShared<FJsonObject>();

			Encoded->SetStringField(TEXT("color_table"), TableName);
			Object.SetObjectField(Name, Encoded);
			return true;
		}
		case ESlateColorStylingMode::UseColor_Specified:
		{
			const FLinearColor C = Color.GetSpecifiedColor();

			if (C == C.GetClamped())
			{
				return WriteNumbers(Object, Name, {C.R, C.G, C.B, C.A});
			}

			const auto Encoded = MakeShared<FJsonObject>();

			Object.SetObjectField(Name, Encoded);
			return WriteNumbers(*Encoded, TEXT("specified"), {C.R, C.G, C.B, C.A});
		}
		default:
			return false;
		}
	}

	FSlateBrush BrushForComparison(FSlateBrush Copy)
	{
		Copy.TintColor = FBrushColorIdentity(Copy.TintColor);
		Copy.OutlineSettings.Color = FBrushColorIdentity(Copy.OutlineSettings.Color);
		return Copy;
	}

	bool SameBrush(const FSlateBrush& A, const FSlateBrush& B)
	{
		const auto& X = A.OutlineSettings;
		const auto& Y = B.OutlineSettings;

		if (!SameColor(A.TintColor, B.TintColor) || !SameColor(X.Color, Y.Color))
		{
			return false;
		}

		const FSlateBrush Left = BrushForComparison(A);
		const FSlateBrush Right = BrushForComparison(B);

		return Left == Right && A.ImageSize.X == B.ImageSize.X && A.ImageSize.Y == B.ImageSize.Y && A.GetResourceObject() == B.GetResourceObject()
			&& A.DrawAs == B.DrawAs && A.Tiling == B.Tiling && A.Mirroring == B.Mirroring
			&& A.Margin == B.Margin && X.CornerRadii == Y.CornerRadii && X.Width == Y.Width
			&& X.RoundingType == Y.RoundingType && X.bUseBrushTransparency == Y.bUseBrushTransparency;
	}

	TSharedPtr<FJsonValue> WriteBrush(const FSlateBrush& Brush, const FSlateBrush* Base,
		LayoutTemplate::FResourceReferences& References, FString* ColorError)
	{
		const auto Object = MakeShared<FJsonObject>();
		const UObject* Asset = Brush.GetResourceObject();

		if (!Base || Asset != Base->GetResourceObject())
		{
			if (Asset)
			{
				const FString Type = ResourceType(*Asset);

				if (!MatchesResourceUse(Type, MaterialDomainName(*Asset), EResourceUse::Brush) || !Asset->IsAsset()
					|| !Asset->GetPathName().StartsWith(TEXT("/Game/")) || !FPackageName::DoesPackageExist(Asset->GetOutermost()->GetName()))
				{
					return nullptr;
				}

				Object->SetStringField(TEXT("resource"), References.Reference(Asset->GetPathName(), Type));
			}
			else if (Base)
			{
				Object->SetField(TEXT("resource"), MakeShared<FJsonValueNull>());
			}
		}

		const FMargin& M = Brush.Margin;

		if ((!Base || Brush.ImageSize.X != Base->ImageSize.X || Brush.ImageSize.Y != Base->ImageSize.Y)
			&& !WriteNumbers(*Object, TEXT("image_size"), {Brush.ImageSize.X, Brush.ImageSize.Y}))
		{
			return nullptr;
		}

		if ((!Base || M != Base->Margin) && !WriteNumbers(*Object, TEXT("margin"), {M.Left, M.Top, M.Right, M.Bottom}))
		{
			return nullptr;
		}

		if ((!Base || Brush.DrawAs != Base->DrawAs) && !WriteMode(*Object, TEXT("draw_as"), DrawModes, Brush.DrawAs))
		{
			return nullptr;
		}

		if ((!Base || Brush.Tiling != Base->Tiling) && !WriteMode(*Object, TEXT("tiling"), TileModes, Brush.Tiling))
		{
			return nullptr;
		}

		if ((!Base || Brush.Mirroring != Base->Mirroring) && !WriteMode(*Object, TEXT("mirroring"), MirrorModes, Brush.Mirroring))
		{
			return nullptr;
		}

		if ((!Base || !SameColor(Brush.TintColor, Base->TintColor)) && !WriteColor(*Object, TEXT("tint"), Brush.TintColor))
		{
			if (ColorError)
			{
				*ColorError = FString(TEXT(".tint")) + Ui(TEXT(" - Cannot preserve Slate color rule, table entry or value."),
					TEXT(" 无法保留 Slate 颜色规则、色表项或颜色值。"));
			}

			return nullptr;
		}

		const auto Settings = MakeShared<FJsonObject>();
		const auto& Outline = Brush.OutlineSettings;
		const auto& R = Outline.CornerRadii;

		if ((!Base || R != Base->OutlineSettings.CornerRadii) && !WriteNumbers(*Settings, TEXT("corner_radii"), {R.X, R.Y, R.Z, R.W}))
		{
			return nullptr;
		}

		if ((!Base || Outline.RoundingType != Base->OutlineSettings.RoundingType)
			&& !WriteMode(*Settings, TEXT("rounding_type"), RoundingModes, Outline.RoundingType))
		{
			return nullptr;
		}

		if ((!Base || !SameColor(Outline.Color, Base->OutlineSettings.Color)) && !WriteColor(*Settings, TEXT("color"), Outline.Color))
		{
			if (ColorError)
			{
				*ColorError = FString(TEXT(".outline_settings.color")) + Ui(TEXT(" - Cannot preserve Slate color rule, table entry or value."),
					TEXT(" 无法保留 Slate 颜色规则、色表项或颜色值。"));
			}

			return nullptr;
		}

		if (!Base || Outline.Width != Base->OutlineSettings.Width)
		{
			if (!FMath::IsFinite(Outline.Width))
			{
				return nullptr;
			}

			Settings->SetNumberField(TEXT("width"), Outline.Width);
		}

		if (!Base || Outline.bUseBrushTransparency != Base->OutlineSettings.bUseBrushTransparency)
		{
			Settings->SetBoolField(TEXT("use_brush_transparency"), Outline.bUseBrushTransparency);
		}

		if (!Settings->Values.IsEmpty())
		{
			Object->SetObjectField(TEXT("outline_settings"), Settings);
		}

		return MakeShared<FJsonValueObject>(Object);
	}
}
