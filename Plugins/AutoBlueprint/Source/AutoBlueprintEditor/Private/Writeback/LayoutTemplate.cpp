#include "Writeback/LayoutTemplate.h"

#include "AutoBlueprintText.h"
#include "Blueprint/UserWidget.h"
#include "Components/BorderSlot.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/GridSlot.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"
#include "Components/SafeZone.h"
#include "Components/SafeZoneSlot.h"
#include "Components/ScaleBox.h"
#include "Components/ScaleBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/Spacer.h"
#include "Components/StackBox.h"
#include "Components/StackBoxSlot.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Components/WidgetSwitcherSlot.h"
#include "Components/WrapBox.h"
#include "Components/WrapBoxSlot.h"
#include "Dom/JsonObject.h"
#include "Widgets/WidgetTypeRegistry.h"
#include "Writeback/WidgetAppearance.h"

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

	bool ReadSlot(FJsonObject& Object, UPanelSlot* Slot, FString& Error)
	{
		if (const UCanvasPanelSlot* Canvas = Cast<UCanvasPanelSlot>(Slot))
		{
			const FAnchors A = Canvas->GetAnchors();
			const FMargin Offsets = Canvas->GetOffsets();
			const FVector2D Align = Canvas->GetAlignment();
			const FObject Anchors = MakeShared<FJsonObject>();

			if (A.Minimum.X > A.Maximum.X || A.Minimum.Y > A.Maximum.Y)
			{
				Error = Ui(TEXT("Slot.LayoutData.Anchors minimum cannot exceed maximum."), TEXT("Slot.LayoutData.Anchors 最小锚点不能大于最大锚点。"));
				return false;
			}

			if ((A.Minimum.X == A.Maximum.X && Offsets.Right < 0)
				|| (A.Minimum.Y == A.Maximum.Y && Offsets.Bottom < 0))
			{
				Error = Ui(TEXT("Slot.LayoutData.Offsets width and height must be nonnegative for fixed anchors."), TEXT("Slot.LayoutData.Offsets 固定锚点的宽高不能为负数。"));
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
			Object.SetNumberField(TEXT("row"), Grid->GetRow());
			Object.SetNumberField(TEXT("column"), Grid->GetColumn());
			Alignment(Object, *Grid);
			return true;
		}

		if (const UGridSlot* Grid = Cast<UGridSlot>(Slot))
		{
			Object.SetNumberField(TEXT("row"), Grid->GetRow());
			Object.SetNumberField(TEXT("column"), Grid->GetColumn());
			Object.SetNumberField(TEXT("row_span"), Grid->GetRowSpan());
			Object.SetNumberField(TEXT("column_span"), Grid->GetColumnSpan());
			return Padded<UGridSlot>(Object, Slot);
		}

		return Sized<UHorizontalBoxSlot>(Object, Slot) || Sized<UVerticalBoxSlot>(Object, Slot)
			|| Sized<UStackBoxSlot>(Object, Slot) || Padded<UButtonSlot>(Object, Slot)
			|| Padded<UBorderSlot>(Object, Slot) || Padded<USizeBoxSlot>(Object, Slot)
			|| Padded<UOverlaySlot>(Object, Slot)
			|| Padded<UScrollBoxSlot>(Object, Slot) || Padded<UWrapBoxSlot>(Object, Slot)
			|| Padded<UWidgetSwitcherSlot>(Object, Slot) || Padded<USafeZoneSlot>(Object, Slot)
			|| (Slot && Slot->GetClass() == UPanelSlot::StaticClass());
	}

	void Orientation(FJsonObject& Props, EOrientation Value)
	{
		Props.SetStringField(TEXT("orientation"), Value == Orient_Horizontal ? TEXT("Horizontal") : TEXT("Vertical"));
	}
	// layout-relevant properties
	void LayoutProperties(FJsonObject& Props, UWidget& Widget)
	{
		Props.SetStringField(TEXT("visibility"), StaticEnum<ESlateVisibility>()->GetNameStringByValue(static_cast<int64>(Widget.GetVisibility())));
		Props.SetBoolField(TEXT("is_enabled"), Widget.GetIsEnabled());
		Props.SetNumberField(TEXT("render_opacity"), Widget.GetRenderOpacity());

		if (const USizeBox* Box = Cast<USizeBox>(&Widget))
		{
			// UE 5.3 exposes numeric getters but no getters for the enable bits.
			PRAGMA_DISABLE_DEPRECATION_WARNINGS
			if (Box->bOverride_WidthOverride)
			{
				Props.SetNumberField(TEXT("width_override"), Box->GetWidthOverride());
			}

			if (Box->bOverride_HeightOverride)
			{
				Props.SetNumberField(TEXT("height_override"), Box->GetHeightOverride());
			}
			PRAGMA_ENABLE_DEPRECATION_WARNINGS
		}
		else if (const UScaleBox* Scale = Cast<UScaleBox>(&Widget))
		{
			Props.SetStringField(TEXT("stretch"), StaticEnum<EStretch::Type>()->GetNameStringByValue(Scale->GetStretch()));
			Props.SetStringField(TEXT("stretch_direction"), StaticEnum<EStretchDirection::Type>()->GetNameStringByValue(Scale->GetStretchDirection()));
			Props.SetNumberField(TEXT("user_specified_scale"), Scale->GetUserSpecifiedScale());
		}
		else if (const USpacer* Spacer = Cast<USpacer>(&Widget))
		{
			const FVector2D Size = Spacer->GetSize();

			Numbers(Props, TEXT("size"), {Size.X, Size.Y});
		}
		else if (const UScrollBox* Scroll = Cast<UScrollBox>(&Widget))
		{
			Orientation(Props, Scroll->GetOrientation());
			Props.SetStringField(TEXT("scrollbar_visibility"), StaticEnum<ESlateVisibility>()->GetNameStringByValue(static_cast<int64>(Scroll->GetScrollBarVisibility())));
		}
		else if (const UWrapBox* Wrap = Cast<UWrapBox>(&Widget))
		{
			const FVector2D Gap = Wrap->GetInnerSlotPadding();

			Orientation(Props, Wrap->GetOrientation());
			Numbers(Props, TEXT("inner_slot_padding"), {Gap.X, Gap.Y});
			if (Wrap->UseExplicitWrapSize())
			{
				Props.SetNumberField(TEXT("wrap_size"), Wrap->GetWrapSize());
			}
		}
		else if (const UUniformGridPanel* Grid = Cast<UUniformGridPanel>(&Widget))
		{
			Props.SetNumberField(TEXT("min_slot_width"), Grid->GetMinDesiredSlotWidth());
			Props.SetNumberField(TEXT("min_slot_height"), Grid->GetMinDesiredSlotHeight());
			Margin(Props, TEXT("slot_padding"), Grid->GetSlotPadding());
		}
		else if (const UStackBox* Stack = Cast<UStackBox>(&Widget))
		{
			Orientation(Props, Stack->GetOrientation());
		}
		else if (const UWidgetSwitcher* Switcher = Cast<UWidgetSwitcher>(&Widget))
		{
			if (Switcher->GetChildrenCount() > 0)
			{
				Props.SetNumberField(TEXT("active_index"), Switcher->GetActiveWidgetIndex());
			}
		}
		else if (const USafeZone* Safe = Cast<USafeZone>(&Widget))
		{
			// GetPad* is protected in 5.3. Read the serialized template flags.
			PRAGMA_DISABLE_DEPRECATION_WARNINGS
			Props.SetBoolField(TEXT("pad_left"), Safe->PadLeft);
			Props.SetBoolField(TEXT("pad_right"), Safe->PadRight);
			Props.SetBoolField(TEXT("pad_top"), Safe->PadTop);
			Props.SetBoolField(TEXT("pad_bottom"), Safe->PadBottom);
			PRAGMA_ENABLE_DEPRECATION_WARNINGS
		}
	}

	struct FTreeWriter
	{
		explicit FTreeWriter(FInstanceReport& InReport)
			: Output(InReport)
		{
		}

		FInstanceReport& Output;
		FResourceReferences References;
		int32 Count = 0;
		FString Error;

		bool WriteNode(UWidget* Widget, FJsonObject& Node, const FString& Path, int32 Depth)
		{
			if (!Widget || ++Count > 1024 || Depth > 32)
			{
				Error = Path + Ui(TEXT(" - Missing widget or layout depth or node limit exceeded."), TEXT("：控件缺失或超出布局层级、节点数限制。"));
				return false;
			}

			UUserWidget* Host = Cast<UUserWidget>(Widget);
			const FString TypeName = Host ? FString(TEXT("UserWidget")) : Widget->GetClass()->GetName();
			const FWidgetTypeDescriptor* Type = FindWidgetType(TypeName);

			if (!Type || (!Host && Type->GetClass() != Widget->GetClass()))
			{
				Error = Path + Ui(TEXT(" - Unsupported widget type "), TEXT("：不支持的控件类型 ")) + TypeName;
				return false;
			}

			Node.SetStringField(TEXT("name"), Widget->GetName());
			Node.SetStringField(TEXT("type"), TypeName);
			Node.SetBoolField(TEXT("is_variable"), Widget->bIsVariable);

			const FObject Props = MakeShared<FJsonObject>();

			LayoutProperties(*Props, *Widget);
			if (!WriteWidgetPropertiesToJson(Node, *Props, *Widget, References, Error))
			{
				Error = Widget->GetName() + TEXT(" ") + Path + Ui(TEXT(" - "), TEXT("：")) + Error;
				return false;
			}

			Node.SetObjectField(TEXT("properties"), Props);

			TArray<TSharedPtr<FJsonValue>> Children;
			auto AddChild = [&](UWidget* Child, FName Binding)
			{
				const FString ChildPath = Path + TEXT("/") + GetNameSafe(Child);
				const FObject ChildNode = MakeShared<FJsonObject>();
				const FObject Slot = MakeShared<FJsonObject>();

				Slot->SetStringField(TEXT("type"), Type->ChildSlot);
				if (Host)
				{
					Slot->SetStringField(TEXT("name"), Binding.ToString());
				}
				else if (!Child || !ReadSlot(*Slot, Child->Slot, Error))
				{
					Error = ChildPath + Ui(TEXT(" - "), TEXT("：")) + (Error.IsEmpty() ? FString(Ui(TEXT("Cannot export this slot type."), TEXT("无法导出当前 Slot 类型。"))) : Error);
					return false;
				}

				ChildNode->SetObjectField(TEXT("slot"), Slot);
				if (!WriteNode(Child, *ChildNode, ChildPath, Depth + 1))
				{
					return false;
				}

				Children.Add(MakeShared<FJsonValueObject>(ChildNode));
				return true;
			};

			if (Host)
			{
				TArray<FName> Slots;

				Node.SetStringField(TEXT("class_path"), Host->GetClass()->GetPathName());

				if (!InstanceProperties::Write(*Host, Node, References, Output, Error))
				{
					return false;
				}

				Host->GetSlotNames(Slots);
				for (FName Name : Slots)
				{
					UWidget* Content = Host->GetContentForSlot(Name);

					if (Content && !AddChild(Content, Name))
					{
						return false;
					}
				}
			}
			else if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
			{
				for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
				{
					if (!AddChild(Panel->GetChildAt(Index), NAME_None))
					{
						return false;
					}
				}
			}

			if (!Children.IsEmpty())
			{
				Node.SetArrayField(TEXT("children"), Children);
			}

			return true;
		}
	};

	bool ExportTree(FJsonObject& Document, UWidget* Root, FString& Error, FInstanceReport& Report)
	{
		FTreeWriter Writer(Report);
		const FObject Node = MakeShared<FJsonObject>();

		if (!Writer.WriteNode(Root, *Node, GetNameSafe(Root), 1))
		{
			Error = Writer.Error;
			return false;
		}

		Document.SetObjectField(TEXT("root"), Node);
		Document.SetObjectField(TEXT("resources"), Writer.References.Resources);
		return true;
	}
}
