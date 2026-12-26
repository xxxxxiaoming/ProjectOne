#include "Widgets/EntryWidgetTemplate.h"

#include "Widgets/AppearanceValues.h"
#include "Brushes/SlateColorBrush.h"
#include "Components/DynamicEntryBox.h"
#include "Components/ListView.h"
#include "Components/TileView.h"
#include "Layout/LayoutSpec.h"
#include "Styling/SlateTypes.h"
#include "UObject/UnrealType.h"

namespace AutoBlueprint
{
	bool ConfigureEntryWidgetTemplate(UWidget& Widget, const FLayoutNode& Node, const FResolvedResources& Resources)
	{
		// These fixed, editor-editable fields have no public setter in UE 5.3.
		const FClassProperty* Entry = FindFProperty<FClassProperty>(Widget.GetClass(), TEXT("EntryWidgetClass"));
		UClass* Class = Node.ReferencedClass.Get();

		if (!Entry || !Class || !Class->IsChildOf(Entry->MetaClass))
		{
			return false;
		}

		Entry->SetObjectPropertyValue_InContainer(&Widget, Class);

		const auto& Fields = Node.Properties.Fields;
		const FLayoutValue& Spacing = *Fields.FindChecked(TEXT("entry_spacing"));
		const FVector2D Gap(Spacing.Elements[0].Number, Spacing.Elements[1].Number);

		if (UDynamicEntryBox* Box = Cast<UDynamicEntryBox>(&Widget))
		{
			Box->SetEntrySpacing(Gap);
			return true;
		}

		UListView& List = *CastChecked<UListView>(&Widget);
		const FFloatProperty* Horizontal = FindFProperty<FFloatProperty>(List.GetClass(), TEXT("HorizontalEntrySpacing"));
		const FFloatProperty* Vertical = FindFProperty<FFloatProperty>(List.GetClass(), TEXT("VerticalEntrySpacing"));

		if (!Horizontal || !Vertical)
		{
			return false;
		}

		Horizontal->SetPropertyValue_InContainer(&List, static_cast<float>(Gap.X));
		Vertical->SetPropertyValue_InContainer(&List, static_cast<float>(Gap.Y));

		const auto* Background = Fields.Find(TEXT("background_color"));
		const auto* Brush = Fields.Find(TEXT("background_brush"));

		if (Background || Brush)
		{
			const FStructProperty* Style = FindFProperty<FStructProperty>(List.GetClass(), TEXT("WidgetStyle"));

			if (!Style || Style->Struct != FTableViewStyle::StaticStruct())
			{
				return false;
			}

			auto& Table = *Style->ContainerPtrToValuePtr<FTableViewStyle>(&List);

			if (Brush)
			{
				Table.SetBackgroundBrush(Appearance::ReadBrush(**Brush, Resources, Table.BackgroundBrush));
			}
			else
			{
				const auto& Channels = (*Background)->Elements;
				const FLinearColor Color(static_cast<float>(Channels[0].Number), static_cast<float>(Channels[1].Number),
					static_cast<float>(Channels[2].Number), static_cast<float>(Channels[3].Number));

				Table.SetBackgroundBrush(FSlateColorBrush(Color));
			}
		}

		const FString& Selection = Fields.FindChecked(TEXT("selection_mode"))->String;

		List.SetSelectionMode(Selection == TEXT("Multi") ? ESelectionMode::Multi
			: Selection == TEXT("None") ? ESelectionMode::None
			: Selection == TEXT("SingleToggle") ? ESelectionMode::SingleToggle : ESelectionMode::Single);

		if (const auto* Direction = Fields.Find(TEXT("orientation")))
		{
			const FByteProperty* Orientation = FindFProperty<FByteProperty>(List.GetClass(), TEXT("Orientation"));

			if (!Orientation)
			{
				return false;
			}

			Orientation->SetPropertyValue_InContainer(&List, (*Direction)->String == TEXT("Horizontal") ? Orient_Horizontal : Orient_Vertical);
		}

		if (UTileView* Tiles = Cast<UTileView>(&List))
		{
			Tiles->SetEntryWidth(static_cast<float>(Fields.FindChecked(TEXT("entry_width"))->Number));
			Tiles->SetEntryHeight(static_cast<float>(Fields.FindChecked(TEXT("entry_height"))->Number));
		}

		return true;
	}
}
