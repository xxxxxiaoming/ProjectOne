#include "Writeback/WidgetAppearance.h"

#include "Widgets/AppearanceValues.h"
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
#include "Brushes/SlateColorBrush.h"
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
			const TCHAR* Prefix = Type == TEXT("Texture2D") ? TEXT("texture")
				: Type == TEXT("StringTable") ? TEXT("table") : TEXT("material");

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
		if (Appearance::SameBrush(Brush, Default))
		{
			return true;
		}

		FString ColorError;
		const auto Value = Appearance::WriteBrush(Brush, nullptr, References, &ColorError);

		if (!Value)
		{
			Error = FString(Field) + (ColorError.IsEmpty()
				? Ui(TEXT(" cannot encode brush or resource."), TEXT(" 无法导出笔刷或其资源。")) : ColorError);
			return false;
		}

		Props.SetField(Field, Value);
		return true;
	}

	bool WriteText(FJsonObject& Props, const UTextBlock& Text, FResourceReferences& References, FString& Error)
	{
		const FSlateFontInfo& Font = Text.GetFont();
		const FByteProperty* Justification = FindFProperty<FByteProperty>(Text.GetClass(), TEXT("Justification"));

		if (Appearance::IsTableColor(Text.GetColorAndOpacity()))
		{
			Error = TEXT("ColorAndOpacity - ") + Appearance::TableError();
			return false;
		}

		if (!Justification || !Appearance::IsFixedColor(Text.GetColorAndOpacity()))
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
		const auto Value = Appearance::WriteText(Text.GetText(), References);

		if (!Value)
		{
			Error = Ui(TEXT("Cannot preserve text identity."), TEXT("无法保留文本身份。"));
			return false;
		}

		Props.SetField(TEXT("text"), Value);
		Props.SetNumberField(TEXT("font_size"), Font.Size);
		Props.SetBoolField(TEXT("auto_wrap_text"), Text.GetAutoWrapText());
		ColorField(Props, TEXT("color"), Text.GetColorAndOpacity().GetSpecifiedColor());
		return true;
	}

	bool WriteEntries(FJsonObject& Node, FJsonObject& Props, UWidget& Widget, FResourceReferences& References, FString& Error)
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

				const auto& DefaultBrush = Style->ContainerPtrToValuePtr<FTableViewStyle>(Defaults)->BackgroundBrush;

				if (!Appearance::SameBrush(Background, DefaultBrush) && Appearance::IsFixedColor(Background.TintColor)
					&& Appearance::SameBrush(Background, FSlateColorBrush(Background.TintColor.GetSpecifiedColor())))
				{
					ColorField(Props, TEXT("background_color"), Background.TintColor.GetSpecifiedColor());
				}
				else if (!WriteBrush(Props, TEXT("background_brush"), Background, DefaultBrush, References, Error))
				{
					return false;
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
			return WriteText(Props, *Text, References, Error);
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
				Error = TEXT("style.") + Error;
				return false;
			}

			if (!States->Values.IsEmpty())
			{
				Props.SetObjectField(TEXT("style"), States);
			}
		}

		return WriteEntries(Node, Props, Widget, References, Error);
	}
}
