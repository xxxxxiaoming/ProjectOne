#include "Writeback/WidgetAppearance.h"

#include "AutoBlueprintText.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/DynamicEntryBox.h"
#include "Components/Image.h"
#include "Components/ListView.h"
#include "Components/TextBlock.h"
#include "Components/TileView.h"
#include "Components/TreeView.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "Misc/PackageName.h"
#include "Styling/SlateTypes.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

namespace AutoBlueprint::LayoutTemplate
{
	FResourceReferences::FResourceReferences()
		: Resources(MakeShared<FJsonObject>())
	{
	}

	FString FResourceReferences::Reference(const FString& Path, const FString& Type)
	{
		FString& Alias = Aliases.FindOrAdd(Path);

		if (Alias.IsEmpty())
		{
			const auto Resource = MakeShared<FJsonObject>();
			const TCHAR* Prefix = Type == TEXT("Texture2D") ? TEXT("texture") : TEXT("material");

			Alias = FString::Printf(TEXT("%s_%d"), Prefix, Aliases.Num());
			Resource->SetStringField(TEXT("object_path"), Path);
			Resources->SetObjectField(Alias, Resource);
		}

		return Alias;
	}

	void ColorField(FJsonObject& Props, const TCHAR* Name, FLinearColor Value)
	{
		Props.SetArrayField(Name, {MakeShared<FJsonValueNumber>(Value.R), MakeShared<FJsonValueNumber>(Value.G),
			MakeShared<FJsonValueNumber>(Value.B), MakeShared<FJsonValueNumber>(Value.A)});
	}

	bool WriteBrush(FJsonObject& Props, const TCHAR* Field, const FSlateBrush& Brush,
		const FSlateBrush& Default, FResourceReferences& References, FString& Error)
	{
		if (Brush == Default)
		{
			return true;
		}

		const UTexture2D* Texture = Cast<UTexture2D>(Brush.GetResourceObject());

		if (!Texture || !Texture->IsAsset() || !Texture->GetPathName().StartsWith(TEXT("/Game/"))
			|| !FPackageName::DoesPackageExist(Texture->GetOutermost()->GetName()))
		{
			Error = FString(Field) + Ui(TEXT(".ResourceObject requires a saved project Texture2D."), TEXT(".ResourceObject 需要已保存的项目 Texture2D。"));
			return false;
		}

		if ((Brush.DrawAs != ESlateBrushDrawType::Image && Brush.DrawAs != ESlateBrushDrawType::Box)
			|| !Brush.TintColor.IsColorSpecified())
		{
			Error = FString(Field) + Ui(TEXT(" cannot represent DrawAs or TintColor."), TEXT(" 无法表达 DrawAs 或 TintColor。"));
			return false;
		}

		const FString Alias = References.Reference(Texture->GetPathName(), TEXT("Texture2D"));
		const TSharedRef<FJsonObject> Value = MakeShared<FJsonObject>();
		const FMargin& M = Brush.Margin;

		Value->SetStringField(TEXT("resource"), Alias);
		Value->SetStringField(TEXT("draw_as"), Brush.DrawAs == ESlateBrushDrawType::Image ? TEXT("Image") : TEXT("Box"));
		Value->SetArrayField(TEXT("margin"), {MakeShared<FJsonValueNumber>(M.Left), MakeShared<FJsonValueNumber>(M.Top),
			MakeShared<FJsonValueNumber>(M.Right), MakeShared<FJsonValueNumber>(M.Bottom)});
		ColorField(*Value, TEXT("tint"), Brush.TintColor.GetSpecifiedColor());
		Props.SetObjectField(Field, Value);
		return true;
	}

	bool WriteText(FJsonObject& Props, const UTextBlock& Text, FString& Error)
	{
		const FSlateFontInfo& Font = Text.GetFont();
		const FByteProperty* Justification = FindFProperty<FByteProperty>(Text.GetClass(), TEXT("Justification"));

		if (!Justification || !Text.GetColorAndOpacity().IsColorSpecified())
		{
			Error = Ui(TEXT("Cannot read Justification or ColorAndOpacity."), TEXT("无法读取 Justification 或 ColorAndOpacity。"));
			return false;
		}

		if (Font.FontObject != GetDefault<UTextBlock>()->GetFont().FontObject)
		{
			if (!Font.FontObject || !Font.FontObject->GetPathName().StartsWith(TEXT("/Game/"))
				|| !FPackageName::DoesPackageExist(Font.FontObject->GetOutermost()->GetName()))
			{
				Error = Ui(TEXT("Font.FontObject requires a saved project font."), TEXT("Font.FontObject 需要已保存的项目字体。"));
				return false;
			}

			Props.SetStringField(TEXT("font"), Font.FontObject->GetPathName());
		}

		const uint8 Align = Justification->GetPropertyValue_InContainer(&Text);

		Props.SetStringField(TEXT("justification"), Align == ETextJustify::Center ? TEXT("Center")
			: Align == ETextJustify::Right ? TEXT("Right") : TEXT("Left"));
		Props.SetStringField(TEXT("text"), Text.GetText().ToString());
		Props.SetNumberField(TEXT("font_size"), Font.Size);
		Props.SetBoolField(TEXT("auto_wrap_text"), Text.GetAutoWrapText());
		ColorField(Props, TEXT("color"), Text.GetColorAndOpacity().GetSpecifiedColor());
		return true;
	}

	bool WriteEntries(FJsonObject& Node, FJsonObject& Props, UWidget& Widget, FString& Error)
	{
		FVector2D Gap;
		UClass* Entry = nullptr;

		if (UDynamicEntryBox* Box = Cast<UDynamicEntryBox>(&Widget))
		{
			Entry = Box->GetEntryWidgetClass().Get();
			Gap = Box->GetEntrySpacing();
		}
		else if (UListView* List = Cast<UListView>(&Widget))
		{
			Entry = List->GetEntryWidgetClass().Get();
			Gap = FVector2D(List->GetHorizontalEntrySpacing(), List->GetVerticalEntrySpacing());

			const ESelectionMode::Type Selection = List->GetSelectionMode();

			Props.SetStringField(TEXT("selection_mode"), Selection == ESelectionMode::Multi ? TEXT("Multi")
				: Selection == ESelectionMode::SingleToggle ? TEXT("SingleToggle")
				: Selection == ESelectionMode::Single ? TEXT("Single") : TEXT("None"));

			if (!List->IsA<UTreeView>())
			{
				Props.SetStringField(TEXT("orientation"), List->GetOrientation() == Orient_Horizontal ? TEXT("Horizontal") : TEXT("Vertical"));
			}

			if (UTileView* Tiles = Cast<UTileView>(List))
			{
				Props.SetNumberField(TEXT("entry_width"), Tiles->GetEntryWidth());
				Props.SetNumberField(TEXT("entry_height"), Tiles->GetEntryHeight());
			}
			else
			{
				const FStructProperty* Style = FindFProperty<FStructProperty>(List->GetClass(), TEXT("WidgetStyle"));

				if (!Style || Style->Struct != FTableViewStyle::StaticStruct())
				{
					Error = Ui(TEXT("Cannot read WidgetStyle."), TEXT("无法读取 WidgetStyle。"));
					return false;
				}

				const FSlateBrush& Background = Style->ContainerPtrToValuePtr<FTableViewStyle>(List)->BackgroundBrush;
				const UObject* Defaults = List->GetClass()->GetDefaultObject();

				if (Background != Style->ContainerPtrToValuePtr<FTableViewStyle>(Defaults)->BackgroundBrush
					&& Background.TintColor.IsColorSpecified())
				{
					ColorField(Props, TEXT("background_color"), Background.TintColor.GetSpecifiedColor());
				}
			}
		}
		else
		{
			return true;
		}

		if (!Entry)
		{
			Error = Ui(TEXT("Missing EntryWidgetClass."), TEXT("缺少 EntryWidgetClass。"));
			return false;
		}

		Node.SetStringField(TEXT("entry_class_path"), Entry->GetPathName());
		Props.SetArrayField(TEXT("entry_spacing"), {MakeShared<FJsonValueNumber>(Gap.X), MakeShared<FJsonValueNumber>(Gap.Y)});
		return true;
	}

	// layout-irrelevant properties
	bool WriteWidgetPropertiesToJson(FJsonObject& Node, FJsonObject& Props, UWidget& Widget,
		FResourceReferences& References, FString& Error)
	{
		if (const UTextBlock* Text = Cast<UTextBlock>(&Widget))
		{
			return WriteText(Props, *Text, Error);
		}

		if (const UImage* Image = Cast<UImage>(&Widget))
		{
			return WriteBrush(Props, TEXT("brush"), Image->GetBrush(), GetDefault<UImage>()->GetBrush(), References, Error);
		}

		if (const UBorder* Border = Cast<UBorder>(&Widget))
		{
			ColorField(Props, TEXT("content_color"), Border->GetContentColorAndOpacity());
			return WriteBrush(Props, TEXT("brush"), Border->Background, GetDefault<UBorder>()->Background, References, Error);
		}

		if (const UButton* Button = Cast<UButton>(&Widget))
		{
			const FButtonStyle& Style = Button->GetStyle();
			const FButtonStyle& Default = GetDefault<UButton>()->GetStyle();
			const TSharedRef<FJsonObject> States = MakeShared<FJsonObject>();

			Props.SetBoolField(TEXT("is_focusable"), Button->GetIsFocusable());
			if (!WriteBrush(*States, TEXT("normal"), Style.Normal, Default.Normal, References, Error)
				|| !WriteBrush(*States, TEXT("hovered"), Style.Hovered, Default.Hovered, References, Error)
				|| !WriteBrush(*States, TEXT("pressed"), Style.Pressed, Default.Pressed, References, Error)
				|| !WriteBrush(*States, TEXT("disabled"), Style.Disabled, Default.Disabled, References, Error))
			{
				return false;
			}

			if (!States->Values.IsEmpty())
			{
				Props.SetObjectField(TEXT("style"), States);
			}
		}

		return WriteEntries(Node, Props, Widget, Error);
	}
}
