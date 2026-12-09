#include "Widgets/WidgetTypeRegistry.h"

#include "Widgets/WidgetBuildHandlers.h"
#include "Components/CanvasPanel.h"
#include "Components/Overlay.h"
#include "Components/HorizontalBox.h"
#include "Components/VerticalBox.h"
#include "Components/Border.h"
#include "Components/SizeBox.h"
#include "Components/ScaleBox.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/Spacer.h"

#include "Components/ScrollBox.h"
#include "Components/WrapBox.h"
#include "Components/GridPanel.h"
#include "Components/UniformGridPanel.h"
#include "Components/StackBox.h"
#include "Components/WidgetSwitcher.h"
#include "Components/SafeZone.h"
#include "Components/NamedSlot.h"
#include "Components/ListView.h"
#include "Components/TileView.h"
#include "Components/TreeView.h"
#include "Components/DynamicEntryBox.h"
#include "Blueprint/UserWidget.h"

namespace AutoBlueprint
{
	const FWidgetTypeDescriptor* FindWidgetType(const FString& Name)
	{
		static const FWidgetTypeDescriptor Types[] =
		{
			{ TEXT("CanvasPanel"), TEXT("Canvas"), EChildPolicy::Panel, &UCanvasPanel::StaticClass, true, nullptr, nullptr, &ApplyCanvasChildSlot },
			{ TEXT("Overlay"), TEXT("Overlay"), EChildPolicy::Panel, &UOverlay::StaticClass, true, nullptr, nullptr, &ApplyOverlayChildSlot },
			{ TEXT("HorizontalBox"), TEXT("HorizontalBox"), EChildPolicy::Panel, &UHorizontalBox::StaticClass, true, nullptr, nullptr, &ApplyHorizontalBoxChildSlot },
			{ TEXT("VerticalBox"), TEXT("VerticalBox"), EChildPolicy::Panel, &UVerticalBox::StaticClass, true, nullptr, nullptr, &ApplyVerticalBoxChildSlot },
			{ TEXT("Border"), TEXT("Border"), EChildPolicy::Single, &UBorder::StaticClass, true, nullptr, &ApplyBorderProperties, &ApplyBorderChildSlot },
			{ TEXT("SizeBox"), TEXT("SizeBox"), EChildPolicy::Single, &USizeBox::StaticClass, true, nullptr, &ApplySizeBoxProperties, &ApplySizeBoxChildSlot },
			{ TEXT("ScaleBox"), TEXT("ScaleBox"), EChildPolicy::Single, &UScaleBox::StaticClass, true, nullptr, &ApplyScaleBoxProperties, &ApplyScaleBoxChildSlot },
			{ TEXT("Button"), TEXT("Button"), EChildPolicy::Single, &UButton::StaticClass, true, nullptr, &ApplyBasicButtonProperties, &ApplyButtonChildSlot },
			{ TEXT("Image"), TEXT(""), EChildPolicy::Leaf, &UImage::StaticClass, true, nullptr, &ApplyImageProperties, nullptr },
			{ TEXT("TextBlock"), TEXT(""), EChildPolicy::Leaf, &UTextBlock::StaticClass, true, nullptr, &ApplyBasicTextProperties, nullptr },
			{ TEXT("Spacer"), TEXT(""), EChildPolicy::Leaf, &USpacer::StaticClass, true, nullptr, &ApplySpacerProperties, nullptr },
			{ TEXT("ScrollBox"), TEXT("ScrollBox"), EChildPolicy::Panel, &UScrollBox::StaticClass, true, nullptr, &ApplyScrollBoxProperties, &ApplyScrollBoxChildSlot },
			{ TEXT("WrapBox"), TEXT("WrapBox"), EChildPolicy::Panel, &UWrapBox::StaticClass, true, nullptr, &ApplyWrapBoxProperties, &ApplyWrapBoxChildSlot },
			{ TEXT("GridPanel"), TEXT("Grid"), EChildPolicy::Panel, &UGridPanel::StaticClass, true, nullptr, nullptr, &ApplyGridChildSlot },
			{ TEXT("UniformGridPanel"), TEXT("UniformGrid"), EChildPolicy::Panel, &UUniformGridPanel::StaticClass, true, nullptr, &ApplyUniformGridPanelProperties, &ApplyUniformGridChildSlot },
			{ TEXT("StackBox"), TEXT("StackBox"), EChildPolicy::Panel, &UStackBox::StaticClass, true, nullptr, &ApplyStackBoxProperties, &ApplyStackBoxChildSlot },
			{ TEXT("WidgetSwitcher"), TEXT("WidgetSwitcher"), EChildPolicy::Panel, &UWidgetSwitcher::StaticClass, true, nullptr, nullptr, &ApplyWidgetSwitcherChildSlot, &ApplySwitcherPage },
			{ TEXT("SafeZone"), TEXT("SafeZone"), EChildPolicy::Single, &USafeZone::StaticClass, true, nullptr, &ApplySafeZoneProperties, &ApplySafeZoneChildSlot },
			{ TEXT("NamedSlot"), TEXT("NamedSlot"), EChildPolicy::Single, &UNamedSlot::StaticClass, true, nullptr, &ApplyNamedSlotProperties, &ApplyNamedSlotChildSlot },
			{ TEXT("UserWidget"), TEXT("UserWidget"), EChildPolicy::NamedSlots, &UUserWidget::StaticClass, true, nullptr, nullptr, nullptr, &FinalizeNamedSlotBindings },
			{ TEXT("ListView"), TEXT(""), EChildPolicy::DataDriven, &UListView::StaticClass, true },
			{ TEXT("TileView"), TEXT(""), EChildPolicy::DataDriven, &UTileView::StaticClass, true },
			{ TEXT("TreeView"), TEXT(""), EChildPolicy::DataDriven, &UTreeView::StaticClass, true },
			{ TEXT("DynamicEntryBox"), TEXT(""), EChildPolicy::DataDriven, &UDynamicEntryBox::StaticClass, true },
		};

		for (const FWidgetTypeDescriptor& Type : Types)
		{
			if (Name == Type.Name)
			{
				return &Type;
			}
		}

		return nullptr;
	}
}
