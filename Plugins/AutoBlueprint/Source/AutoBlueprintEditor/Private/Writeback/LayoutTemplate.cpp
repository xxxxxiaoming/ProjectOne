#include "Writeback/LayoutTemplate.h"

#include "Blueprint/UserWidget.h"
#include "Components/BorderSlot.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/GridSlot.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"
#include "Components/SafeZoneSlot.h"
#include "Components/ScaleBoxSlot.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/StackBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcherSlot.h"
#include "Components/WrapBoxSlot.h"
#include "Dom/JsonObject.h"
#include "Widgets/WidgetTypeRegistry.h"

#include <initializer_list>

namespace AutoBlueprint::LayoutTemplate
{
	using FObject = TSharedPtr<FJsonObject>;

	void Numbers(FJsonObject& Object, const TCHAR* Key, std::initializer_list<double> Values)
	{
		TArray<TSharedPtr<FJsonValue>> Array;

		for (double Value : Values)
		{
			Array.Add(MakeShared<FJsonValueNumber>(Value));
		}

		Object.SetArrayField(Key, Array);
	}

	void Margin(FJsonObject& Object, const TCHAR* Key, FMargin Value)
	{
		Numbers(Object, Key, {Value.Left, Value.Top, Value.Right, Value.Bottom});
	}

	template<typename T>
	void Alignment(FJsonObject& Object, const T& Slot)
	{
		const TCHAR* Horizontal[] = { TEXT("Fill"), TEXT("Left"), TEXT("Center"), TEXT("Right") };
		const TCHAR* Vertical[] = { TEXT("Fill"), TEXT("Top"), TEXT("Center"), TEXT("Bottom") };
		const int32 H = Slot.GetHorizontalAlignment();
		const int32 V = Slot.GetVerticalAlignment();

		Object.SetStringField(TEXT("horizontal_alignment"), H >= 0 && H < 4 ? Horizontal[H] : TEXT("Invalid"));
		Object.SetStringField(TEXT("vertical_alignment"), V >= 0 && V < 4 ? Vertical[V] : TEXT("Invalid"));
	}

	template<typename T>
	bool Padded(FJsonObject& Object, UPanelSlot* Slot)
	{
		const T* Typed = Cast<T>(Slot);

		if (!Typed)
		{
			return false;
		}

		Alignment(Object, *Typed);
		Margin(Object, TEXT("padding"), Typed->GetPadding());
		return true;
	}

	template<typename T>
	bool Sized(FJsonObject& Object, UPanelSlot* Slot)
	{
		if (!Padded<T>(Object, Slot))
		{
			return false;
		}

		const FSlateChildSize Size = CastChecked<T>(Slot)->GetSize();

		Object.SetStringField(TEXT("size_rule"), Size.SizeRule == ESlateSizeRule::Fill ? TEXT("Fill") : TEXT("Auto"));
		Object.SetNumberField(TEXT("fill"), Size.Value);
		return true;
	}

	bool ReadSlot(FJsonObject& Object, UPanelSlot* Slot)
	{
		if (const UCanvasPanelSlot* Canvas = Cast<UCanvasPanelSlot>(Slot))
		{
			const FAnchors A = Canvas->GetAnchors();
			const FMargin Offsets = Canvas->GetOffsets();
			const FVector2D Align = Canvas->GetAlignment();
			const FObject Anchors = MakeShared<FJsonObject>();

			if (A.Minimum.X > A.Maximum.X || A.Minimum.Y > A.Maximum.Y
				|| (A.Minimum.X == A.Maximum.X && Offsets.Right < 0)
				|| (A.Minimum.Y == A.Maximum.Y && Offsets.Bottom < 0))
			{
				return false;
			}

			Numbers(*Anchors, TEXT("min"), {A.Minimum.X, A.Minimum.Y});
			Numbers(*Anchors, TEXT("max"), {A.Maximum.X, A.Maximum.Y});
			Object.SetObjectField(TEXT("anchors"), Anchors);
			Margin(Object, TEXT("offsets"), Offsets);
			Numbers(Object, TEXT("alignment"), {Align.X, Align.Y});
			Object.SetBoolField(TEXT("auto_size"), Canvas->GetAutoSize());
			Object.SetNumberField(TEXT("z_order"), Canvas->GetZOrder());
			return true;
		}

		if (const UScaleBoxSlot* Scale = Cast<UScaleBoxSlot>(Slot))
		{
			Alignment(Object, *Scale);
			return true;
		}

		if (const UUniformGridSlot* Grid = Cast<UUniformGridSlot>(Slot))
		{
			Alignment(Object, *Grid);
			return true;
		}

		return Sized<UHorizontalBoxSlot>(Object, Slot) || Sized<UVerticalBoxSlot>(Object, Slot)
			|| Padded<UStackBoxSlot>(Object, Slot) || Padded<UButtonSlot>(Object, Slot)
			|| Padded<UBorderSlot>(Object, Slot) || Padded<USizeBoxSlot>(Object, Slot)
			|| Padded<UOverlaySlot>(Object, Slot) || Padded<UGridSlot>(Object, Slot)
			|| Padded<UScrollBoxSlot>(Object, Slot) || Padded<UWrapBoxSlot>(Object, Slot)
			|| Padded<UWidgetSwitcherSlot>(Object, Slot) || Padded<USafeZoneSlot>(Object, Slot)
			|| (Slot && Slot->GetClass() == UPanelSlot::StaticClass());
	}

	void WriteWidgetPropertiesToJson(FJsonObject& Node, UWidget& Widget)
	{
		const FObject* Existing = nullptr;
		FObject Props = Node.TryGetObjectField(TEXT("properties"), Existing) ? *Existing : MakeShared<FJsonObject>();

		if (const UTextBlock* Text = Cast<UTextBlock>(&Widget))
		{
			Props->SetNumberField(TEXT("font_size"), Text->GetFont().Size);
		}
		else if (const USizeBox* Box = Cast<USizeBox>(&Widget))
		{
			// UE 5.3 exposes the numeric getters but no getters for the enable bits.
			PRAGMA_DISABLE_DEPRECATION_WARNINGS
			if (Box->bOverride_WidthOverride)
			{
				Props->SetNumberField(TEXT("width_override"), Box->GetWidthOverride());
			}
			else
			{
				Props->RemoveField(TEXT("width_override"));
			}

			if (Box->bOverride_HeightOverride)
			{
				Props->SetNumberField(TEXT("height_override"), Box->GetHeightOverride());
			}
			else
			{
				Props->RemoveField(TEXT("height_override"));
			}
			PRAGMA_ENABLE_DEPRECATION_WARNINGS
		}

		if (!Existing && !Props->Values.IsEmpty())
		{
			Node.SetObjectField(TEXT("properties"), Props);
		}
	}

	bool Project(FJsonObject& Node, UWidget* Widget, const FWidgetTypeDescriptor* Parent, FString& Error)
	{
		const FString Name = Node.GetStringField(TEXT("name"));
		const FWidgetTypeDescriptor* Type = FindWidgetType(Node.GetStringField(TEXT("type")));

		if (!Widget || !Name.Equals(Widget->GetName(), ESearchCase::CaseSensitive) || !Type
			|| (Type->Children == EChildPolicy::NamedSlots
				? Widget->GetClass()->GetPathName() != Node.GetStringField(TEXT("class_path"))
				: Widget->GetClass() != Type->GetClass()))
		{
			Error = TEXT("控件名称、顺序或类型与源布局不一致：") + Name;
			return false;
		}

		const FObject* Slot = nullptr;
		const bool bHasSlot = Node.TryGetObjectField(TEXT("slot"), Slot);

		if (bHasSlot != (Parent != nullptr) || (Parent && ((*Slot)->GetStringField(TEXT("type")) != Parent->ChildSlot
			|| (Parent->Children != EChildPolicy::NamedSlots && !ReadSlot(**Slot, Widget->Slot)))))
		{
			Error = TEXT("插槽类型或布局值无法回写：") + Name;
			return false;
		}

		WriteWidgetPropertiesToJson(Node, *Widget);

		const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
		const int32 Count = Node.TryGetArrayField(TEXT("children"), Children) ? Children->Num() : 0;
		UPanelWidget* Panel = Cast<UPanelWidget>(Widget);
		UUserWidget* Host = Cast<UUserWidget>(Widget);
		int32 TemplateCount = Panel ? Panel->GetChildrenCount() : 0;

		if (Host)
		{
			TArray<FName> Names;

			Host->GetSlotNames(Names);
			for (FName SlotName : Names)
			{
				if (Host->GetContentForSlot(SlotName))
				{
					++TemplateCount;
				}
			}
		}

		if (TemplateCount != Count)
		{
			Error = TEXT("子控件数量与源布局不一致：") + Name;
			return false;
		}

		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FObject Child = (*Children)[Index]->AsObject();
			UWidget* Template = nullptr;

			if (Host)
			{
				const FObject* Binding = nullptr;
				FString SlotName;

				if (Child->TryGetObjectField(TEXT("slot"), Binding) && (*Binding)->TryGetStringField(TEXT("name"), SlotName))
				{
					Template = Host->GetContentForSlot(FName(*SlotName));
				}
			}
			else if (Panel)
			{
				Template = Panel->GetChildAt(Index);
			}

			if (!Project(*Child, Template, Type, Error))
			{
				return false;
			}
		}

		return true;
	}
}
