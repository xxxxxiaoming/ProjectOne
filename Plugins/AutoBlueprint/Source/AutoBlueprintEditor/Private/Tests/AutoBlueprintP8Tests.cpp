#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AutoBlueprintLibrary.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/GridPanel.h"
#include "Components/GridSlot.h"
#include "Components/SafeZone.h"
#include "Components/SafeZoneSlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/StackBox.h"
#include "Components/StackBoxSlot.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Components/WidgetSwitcherSlot.h"
#include "Components/WrapBox.h"
#include "Components/WrapBoxSlot.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Layout/LayoutValidation.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "PackageTools.h"
#include "Templates/SubclassOf.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "WidgetBlueprint.h"

namespace AutoBlueprintP8Tests
{
	template <typename TSlot>
	TSlot* ChildSlot(const UWidgetTree& Tree, const TCHAR* Name)
	{
		const UWidget* Widget = Tree.FindWidget(FName(Name));

		return Widget ? Cast<TSlot>(Widget->Slot) : nullptr;
	}

	void Inspect(FAutomationTestBase& Test, const UWidgetTree& Tree)
	{
		const UScrollBox* Vertical = Cast<UScrollBox>(Tree.FindWidget(TEXT("ScrollVertical")));
		const UScrollBox* Horizontal = Cast<UScrollBox>(Tree.FindWidget(TEXT("ScrollHorizontal")));
		const UScrollBoxSlot* Line = ChildSlot<UScrollBoxSlot>(Tree, TEXT("Line1"));

		Test.TestTrue(TEXT("Vertical list retains order, padding and alignment"), Vertical && Line
			&& Vertical->GetOrientation() == Orient_Vertical && Vertical->GetScrollBarVisibility() == ESlateVisibility::Hidden
			&& Vertical->GetChildrenCount() == 6
			&& Vertical->GetChildAt(5) == Tree.FindWidget(TEXT("Line6"))
			&& Line->GetPadding() == FMargin(6, 2, 0, 2) && Line->GetHorizontalAlignment() == HAlign_Left);
		Test.TestTrue(TEXT("Horizontal list has a visible native scrollbar"), Horizontal
			&& Horizontal->GetOrientation() == Orient_Horizontal && Horizontal->GetScrollBarVisibility() == ESlateVisibility::Visible);

		const UWrapBox* Wrap = Cast<UWrapBox>(Tree.FindWidget(TEXT("WrappedLabels")));
		const UWrapBoxSlot* Tag = ChildSlot<UWrapBoxSlot>(Tree, TEXT("Tag1"));

		Test.TestTrue(TEXT("Wrap threshold, direction and spacing survive"), Wrap && Tag && Wrap->UseExplicitWrapSize()
			&& Wrap->GetWrapSize() == 190 && Wrap->GetInnerSlotPadding() == FVector2D(10, 6)
			&& Wrap->GetOrientation() == Orient_Horizontal && Tag->GetPadding() == FMargin(4, 1, 4, 1)
			&& Tag->GetVerticalAlignment() == VAlign_Center);

		const UGridPanel* Grid = Cast<UGridPanel>(Tree.FindWidget(TEXT("SpannedCells")));
		const UGridSlot* Title = ChildSlot<UGridSlot>(Tree, TEXT("GridTitle"));
		const UGridSlot* Left = ChildSlot<UGridSlot>(Tree, TEXT("GridLeft"));
		const UGridSlot* Right = ChildSlot<UGridSlot>(Tree, TEXT("GridRight"));

		Test.TestTrue(TEXT("Grid slots retain both axes and spans"), Grid && Title && Left && Right
			&& Title->GetColumnSpan() == 2 && Title->GetPadding() == FMargin(4, 2, 4, 2)
			&& Left->GetRow() == 1 && Left->GetRowSpan() == 2 && Right->GetColumn() == 1);

		const UUniformGridPanel* Equal = Cast<UUniformGridPanel>(Tree.FindWidget(TEXT("EqualCells")));
		const UUniformGridSlot* Cell = ChildSlot<UUniformGridSlot>(Tree, TEXT("CellB"));

		Test.TestTrue(TEXT("Uniform grid retains panel sizing and cell placement"), Equal && Cell
			&& Equal->GetMinDesiredSlotWidth() == 100 && Equal->GetMinDesiredSlotHeight() == 40
			&& Equal->GetSlotPadding() == FMargin(5, 2, 5, 2) && Cell->GetColumn() == 1
			&& Cell->GetRow() == 0 && Cell->GetHorizontalAlignment() == HAlign_Right);

		const UStackBox* Stack = Cast<UStackBox>(Tree.FindWidget(TEXT("StackedActions")));
		const UStackBoxSlot* Auto = ChildSlot<UStackBoxSlot>(Tree, TEXT("ActionA"));
		const UStackBoxSlot* Fill = ChildSlot<UStackBoxSlot>(Tree, TEXT("ActionB"));

		Test.TestTrue(TEXT("Stack retains orientation, automatic size and fill weight"), Stack && Auto && Fill
			&& Stack->GetOrientation() == Orient_Horizontal && Auto->GetSize().SizeRule == ESlateSizeRule::Automatic
			&& Fill->GetSize().SizeRule == ESlateSizeRule::Fill && Fill->GetSize().Value == 2
			&& Fill->GetPadding() == FMargin(8, 0, 0, 0));

		const UWidgetSwitcher* Pages = Cast<UWidgetSwitcher>(Tree.FindWidget(TEXT("Pages")));
		const UWidgetSwitcherSlot* Page = ChildSlot<UWidgetSwitcherSlot>(Tree, TEXT("SecondPage"));

		Test.TestTrue(TEXT("Switcher opens on the second page"), Pages && Page && Pages->GetActiveWidgetIndex() == 1
			&& Pages->GetActiveWidget() == Tree.FindWidget(TEXT("SecondPage")) && Page->GetPadding() == FMargin(7, 2, 0, 0));

		const USafeZone* Zone = Cast<USafeZone>(Tree.FindWidget(TEXT("SafeEdges")));
		const USafeZoneSlot* Safe = ChildSlot<USafeZoneSlot>(Tree, TEXT("SafeLabel"));

		Test.TestTrue(TEXT("Safe zone slot retains inset and alignment"), Zone && Safe
			&& Safe->GetPadding() == FMargin(6, 4, 6, 4) && Safe->GetHorizontalAlignment() == HAlign_Right
			&& Safe->GetVerticalAlignment() == VAlign_Bottom);

		// The native side getters are protected in UE 5.3.
		for (FName Side : { FName(TEXT("PadLeft")), FName(TEXT("PadRight")), FName(TEXT("PadTop")), FName(TEXT("PadBottom")) })
		{
			const FBoolProperty* Flag = FindFProperty<FBoolProperty>(USafeZone::StaticClass(), Side);
			const bool bExpected = Side == TEXT("PadRight") || Side == TEXT("PadTop");

			Test.TestTrue(*Side.ToString(), Zone && Flag && Flag->GetPropertyValue_InContainer(Zone) == bExpected);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintP8ReloadTest, "AutoBlueprint.P8.PanelsSaveReload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintP8ReloadTest::RunTest(const FString& Parameters)
{
	FString Json;
	FAutoBlueprintValidationResult Read;

	if (!TestTrue(TEXT("Read bundled P8 layout"), AutoBlueprint::ReadLayoutFile(
		TEXT("Plugins/AutoBlueprint/Examples/p8_panels.layout.json"), Json, Read)))
	{
		return false;
	}

	const FString Name = TEXT("WBP_P8_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);

	Json.ReplaceInline(TEXT("WBP_P8_Panels"), *Name);

	const FAutoBlueprintGenerationResult Result = UAutoBlueprintLibrary::GenerateFromLayout(Json, FAutoBlueprintBuildOptions());

	if (!TestTrue(TEXT("Generated, compiled and saved"), Result.bSuccess && Result.Widget.bCompiled && Result.Widget.bSaved))
	{
		return false;
	}

	TArray<UPackage*> Packages;
	UPackage* Package = FindPackage(nullptr, *Result.Widget.CreatedPackageName);

	if (!TestNotNull(TEXT("Saved package in memory"), Package))
	{
		return false;
	}

	Packages.Add(Package);
	if (!TestTrue(TEXT("Unload saved package"), UPackageTools::UnloadPackages(Packages))
		|| !TestNull(TEXT("Package gone before reload"), FindPackage(nullptr, *Result.Widget.CreatedPackageName)))
	{
		return false;
	}

	TStrongObjectPtr<UWidgetBlueprint> Blueprint(LoadObject<UWidgetBlueprint>(nullptr, *Result.Widget.TargetAssetPath));

	if (!TestTrue(TEXT("Reload template tree"), Blueprint.IsValid() && Blueprint->WidgetTree && Blueprint->GeneratedClass))
	{
		return false;
	}

	AutoBlueprintP8Tests::Inspect(*this, *Blueprint->WidgetTree);

	UWorld* World = GEditor->GetEditorWorldContext().World();
	const TSubclassOf<UUserWidget> WidgetClass(Blueprint->GeneratedClass.Get());

	if (!TestNotNull(TEXT("Editor world"), World))
	{
		return false;
	}

	TStrongObjectPtr<UUserWidget> Instance(CreateWidget<UUserWidget>(World, WidgetClass));

	if (!TestTrue(TEXT("Instantiate saved tree"), Instance.IsValid() && Instance->WidgetTree))
	{
		return false;
	}

	AutoBlueprintP8Tests::Inspect(*this, *Instance->WidgetTree);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintP8InvalidTest, "AutoBlueprint.P8.InvalidPanelsNoWrites",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintP8InvalidTest::RunTest(const FString& Parameters)
{
	struct FCase
	{
		const TCHAR* Parent;
		const TCHAR* Properties;
		const TCHAR* Slot;
		int32 ChildCount;
		const TCHAR* Code;
		const TCHAR* Path;
	};

	const FCase Cases[] =
	{
		{ TEXT("WidgetSwitcher"), TEXT("{\"active_index\":0}"), TEXT("{}"), 0, TEXT("INVALID_VALUE"), TEXT("$.root.properties.active_index") },
		{ TEXT("WidgetSwitcher"), TEXT("{\"active_index\":1}"), TEXT("{\"type\":\"WidgetSwitcher\"}"), 1, TEXT("INVALID_VALUE"), TEXT("$.root.properties.active_index") },
		{ TEXT("GridPanel"), TEXT("{}"), TEXT("{\"type\":\"Grid\",\"row\":-1}"), 1, TEXT("INVALID_VALUE"), TEXT("$.root.children[0].slot.row") },
		{ TEXT("GridPanel"), TEXT("{}"), TEXT("{\"type\":\"Grid\",\"column_span\":0}"), 1, TEXT("INVALID_VALUE"), TEXT("$.root.children[0].slot.column_span") },
		{ TEXT("UniformGridPanel"), TEXT("{}"), TEXT("{\"type\":\"UniformGrid\",\"padding\":[0,0,0,0]}"), 1, TEXT("UNKNOWN_FIELD"), TEXT("$.root.children[0].slot.padding") },
		{ TEXT("StackBox"), TEXT("{}"), TEXT("{\"type\":\"WrapBox\"}"), 1, TEXT("INVALID_SLOT"), TEXT("$.root.children[0].slot.type") },
		{ TEXT("SafeZone"), TEXT("{}"), TEXT("{\"type\":\"SafeZone\"}"), 2, TEXT("INVALID_CHILD_COUNT"), TEXT("$.root.children") }
	};

	FAutoBlueprintBuildOptions Options;

	Options.bWriteReport = false;

	for (const FCase& Case : Cases)
	{
		const FString Package = TEXT("/Game/UI/AutoBlueprintTests/WBP_P8_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		TArray<FString> Children;

		for (int32 Index = 0; Index < Case.ChildCount; ++Index)
		{
			Children.Add(FString::Printf(TEXT("{\"type\":\"Spacer\",\"name\":\"Item%d\",\"is_variable\":false,\"slot\":%s}"), Index, Case.Slot));
		}

		const FString Json = FString::Printf(TEXT("{\"schema_version\":1,\"design\":{\"width\":640,\"height\":480},")
			TEXT("\"asset\":{\"package_path\":\"%s\"},\"root\":{\"type\":\"%s\",\"name\":\"RootPanel\",\"is_variable\":false,")
			TEXT("\"properties\":%s,\"children\":[%s]}}"), *Package, Case.Parent, Case.Properties, *FString::Join(Children, TEXT(",")));
		const FAutoBlueprintBuildResult Result = UAutoBlueprintLibrary::BuildWidgetBlueprint(Json, Options);
		const bool bLocated = Result.Diagnostics.ContainsByPredicate([&Case](const FAutoBlueprintDiagnostic& Diagnostic)
		{
			return Diagnostic.Code == Case.Code && Diagnostic.JsonPath == Case.Path;
		});

		TestTrue(Case.Path, bLocated && !Result.bSuccess && !Result.bAssetCreated);
		TestNull(TEXT("Rejected package absent from memory"), FindPackage(nullptr, *Package));
		TestFalse(TEXT("Rejected package absent from disk"), FPackageName::DoesPackageExist(Package));
	}

	return true;
}

#endif
