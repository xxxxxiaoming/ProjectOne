#include "Widgets/WidgetTreeBuilder.h"

#include "AutoBlueprintTypes.h"
#include "Blueprint/WidgetTree.h"
#include "Widgets/InstanceProperties/InstanceProperties.h"
#include "Blueprint/UserWidget.h"
#include "Components/PanelWidget.h"
#include "Components/PanelSlot.h"
#include "Components/Widget.h"
#include "Layout/LayoutSpec.h"
#include "WidgetBlueprint.h"
#include "Widgets/WidgetBuildHandlers.h"
#include "Widgets/EntryWidgetTemplate.h"
#include "Widgets/WidgetTypeRegistry.h"

namespace AutoBlueprint
{
	namespace WidgetTreeBuild
	{
		void AddDiagnostic(TArray<FAutoBlueprintDiagnostic>& Diagnostics, const FLayoutNode& Node,
			const TCHAR* Code, const FString& Message)
		{
			FAutoBlueprintDiagnostic& Diagnostic = Diagnostics.AddDefaulted_GetRef();

			Diagnostic.Code = Code;
			Diagnostic.JsonPath = Node.JsonPath;
			Diagnostic.WidgetName = Node.Name.ToString();
			Diagnostic.Message = Message;
		}

		bool ValidateNode(const FLayoutNode& Node, TArray<FAutoBlueprintDiagnostic>& Diagnostics)
		{
			const FWidgetTypeDescriptor* Type = FindWidgetType(Node.Type);

			if (!Type || !Type->bCanBuild)
			{
				AddDiagnostic(Diagnostics, Node, TEXT("BUILD_WIDGET_NOT_IMPLEMENTED"),
					TEXT("This protocol type has no build handler."));
				return false;
			}

			// Data-driven widgets need a separate item/entry strategy, never the AddChild traversal.
			if (Type->Children == EChildPolicy::DataDriven && !Node.Children.IsEmpty())
			{
				AddDiagnostic(Diagnostics, Node, TEXT("INVALID_CHILD_COUNT"),
					TEXT("Runtime entry containers cannot contain layout children."));
				return false;
			}

			if (Type->ValidateBuild && !Type->ValidateBuild(Node, Diagnostics))
			{
				return false;
			}

			for (const FLayoutNode& Child : Node.Children)
			{
				if (!ValidateNode(Child, Diagnostics))
				{
					return false;
				}
			}

			return true;
		}

		UWidget* ConstructNode(UWidgetTree& Tree, const FLayoutNode& Node, UWidget* Parent,
			const FWidgetTypeDescriptor* ParentType, const FResolvedResources& Resources, TArray<FAutoBlueprintDiagnostic>& Diagnostics)
		{
			const FWidgetTypeDescriptor* Type = FindWidgetType(Node.Type);

			// Resource resolution can run editor callbacks after preflight, including class reinstancing.
			if ((Type->Children == EChildPolicy::NamedSlots || Type->Children == EChildPolicy::DataDriven)
				&& (!Node.ReferencedClass.IsValid()
				|| Node.ReferencedClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)))
			{
				AddDiagnostic(Diagnostics, Node, TEXT("WIDGET_CLASS_NOT_READY"), TEXT("The component class changed during generation."));
				return nullptr;
			}

			// Construct a designer template. CreateWidget would initialize the reused class in the editor.
			UWidget* Widget = Type->Children == EChildPolicy::NamedSlots
				? NewObject<UUserWidget>(&Tree, Node.ReferencedClass.Get(), Node.Name, RF_Transactional)
				: Tree.ConstructWidget<UWidget>(Type->GetClass(), Node.Name);

			if (!Widget)
			{
				AddDiagnostic(Diagnostics, Node, TEXT("WIDGET_TREE_BUILD_FAILED"), TEXT("Cannot construct the requested widget template."));
				return nullptr;
			}

			// Attach immediately so the Blueprint-owned tree retains every successfully created template.
			if (ParentType && ParentType->Children == EChildPolicy::NamedSlots)
			{
				UUserWidget* Host = CastChecked<UUserWidget>(Parent);
				const FName SlotName(*Node.Slot.Fields.FindChecked(TEXT("name"))->String);

				Host->SetContentForSlot(SlotName, Widget);
			}
			else if (Parent)
			{
				UPanelWidget* Panel = Cast<UPanelWidget>(Parent);
				UPanelSlot* Slot = Panel ? Panel->AddChild(Widget) : nullptr;

				if (!Slot || !ParentType->ApplyChildSlot || !ParentType->ApplyChildSlot(*Slot, Node.Slot))
				{
					AddDiagnostic(Diagnostics, Node, TEXT("WIDGET_TREE_BUILD_FAILED"), TEXT("The parent did not create the registered child Slot."));
					return nullptr;
				}
			}
			else
			{
				Tree.RootWidget = Widget;
			}

			ApplyCommonWidgetProperties(*Widget, Node);

			if (Type->Children == EChildPolicy::NamedSlots
				&& !InstanceProperties::Apply(*CastChecked<UUserWidget>(Widget), Node, Resources, Diagnostics))
			{
				return nullptr;
			}

			if (Type->Children == EChildPolicy::DataDriven)
			{
				if (!ConfigureEntryWidgetTemplate(*Widget, Node, Resources))
				{
					AddDiagnostic(Diagnostics, Node, TEXT("ENTRY_TEMPLATE_PROPERTY_UNAVAILABLE"),
						TEXT("The native UMG entry template does not expose the expected UE 5.3 properties."));
					return nullptr;
				}

				return Widget;
			}

			if (Type->ApplyProperties)
			{
				Type->ApplyProperties(*Widget, Node, Resources);
			}

			for (const FLayoutNode& Child : Node.Children)
			{
				if (!ConstructNode(Tree, Child, Widget, Type, Resources, Diagnostics))
				{
					return nullptr;
				}
			}

			if (Type->AfterChildren)
			{
				Type->AfterChildren(*Widget, Node);
			}

			return Widget;
		}
	}

	bool ValidateLayoutBuildCapabilities(const FLayoutSpec& Layout, TArray<FAutoBlueprintDiagnostic>& Diagnostics)
	{
		return WidgetTreeBuild::ValidateNode(Layout.Root, Diagnostics);
	}

	bool BuildLayoutWidgetTree(UWidgetBlueprint& Blueprint, const FLayoutSpec& Layout, const FResolvedResources& Resources,
		TArray<FAutoBlueprintDiagnostic>& Diagnostics)
	{
		if (!Blueprint.WidgetTree)
		{
			Blueprint.WidgetTree = NewObject<UWidgetTree>(&Blueprint, TEXT("WidgetTree"), RF_Transactional);
		}

		if (!Blueprint.WidgetTree || Blueprint.WidgetTree->RootWidget)
		{
			WidgetTreeBuild::AddDiagnostic(Diagnostics, Layout.Root, TEXT("WIDGET_TREE_BUILD_FAILED"),
				TEXT("The new Widget Blueprint must have an empty template tree."));
			return false;
		}

		return PopulateLayoutTree(*Blueprint.WidgetTree, Layout, Resources, Diagnostics);
	}

	bool PopulateLayoutTree(UWidgetTree& Tree, const FLayoutSpec& Layout, const FResolvedResources& Resources,
		TArray<FAutoBlueprintDiagnostic>& Diagnostics)
	{
		return WidgetTreeBuild::ConstructNode(Tree, Layout.Root, nullptr, nullptr, Resources, Diagnostics) != nullptr;
	}
}
