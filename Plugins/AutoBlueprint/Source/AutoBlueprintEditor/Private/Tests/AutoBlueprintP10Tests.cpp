#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AutoBlueprintLibrary.h"
#include "Assets/WidgetBlueprintWriter.h"
#include "Blueprint/IUserObjectListEntry.h"
#include "Blueprint/UserWidget.h"
#include "Components/DynamicEntryBox.h"
#include "Components/ListView.h"
#include "Components/TileView.h"
#include "Components/TreeView.h"
#include "Curves/CurveFloat.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Layout/LayoutValidation.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "PackageTools.h"
#include "Templates/SubclassOf.h"
#include "Styling/SlateTypes.h"
#include "UObject/UnrealType.h"
#include "Widgets/SWidget.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "WidgetBlueprint.h"

namespace AutoBlueprintP10Tests
{
	FString UniqueDirectory()
	{
		return TEXT("/Game/UI/AutoBlueprintTests/P10_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT("/");
	}

	bool ReadFixture(const TCHAR* File, const FString& Directory, FString& Json)
	{
		const FString Path = FString(TEXT("Plugins/AutoBlueprint/Examples/")) + File + TEXT(".layout.json");
		FAutoBlueprintValidationResult Read;

		if (!AutoBlueprint::ReadLayoutFile(Path, Json, Read))
		{
			return false;
		}

		Json.ReplaceInline(TEXT("/Game/UI/AutoBlueprintTests/P10/"), *Directory);
		return true;
	}

	bool MakeEntry(FAutomationTestBase& Test, const FString& Directory, bool bListInterface)
	{
		FString Json;
		FAutoBlueprintBuildOptions Options;

		Options.bSave = !bListInterface;
		if (!Test.TestTrue(TEXT("Read entry layout"), ReadFixture(TEXT("p10_entry"), Directory, Json)))
		{
			return false;
		}

		const FAutoBlueprintBuildResult Result = UAutoBlueprintLibrary::BuildWidgetBlueprint(Json, Options);

		if (!Test.TestTrue(TEXT("Build entry fixture"), Result.bSuccess) || !bListInterface)
		{
			return Result.bSuccess;
		}

		UWidgetBlueprint* Blueprint = FindObject<UWidgetBlueprint>(nullptr, *Result.TargetAssetPath);

		if (!Test.TestNotNull(TEXT("Find unsaved entry"), Blueprint)
			|| !Test.TestTrue(TEXT("Add native entry interface"), FBlueprintEditorUtils::ImplementNewInterface(
				Blueprint, UUserObjectListEntry::StaticClass()->GetClassPathName())))
		{
			return false;
		}

		const auto Saved = AutoBlueprint::CompileAndSaveWidgetBlueprint(*Blueprint, true);

		return Test.TestTrue(TEXT("Save compiled entry dependency"), Saved.bSaved && Saved.bCompiled);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintP10ViewsTest, "AutoBlueprint.P10.SavedViewsAndEntries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintP10ViewsTest::RunTest(const FString& Parameters)
{
	const FString Directory = AutoBlueprintP10Tests::UniqueDirectory();
	FString Json;

	if (!AutoBlueprintP10Tests::MakeEntry(*this, Directory, true)
		|| !TestTrue(TEXT("Read example page"), AutoBlueprintP10Tests::ReadFixture(TEXT("p10_views"), Directory, Json)))
	{
		return false;
	}

	const FAutoBlueprintBuildResult Result = UAutoBlueprintLibrary::GenerateFromLayout(Json, FAutoBlueprintBuildOptions()).Widget;

	if (!TestTrue(TEXT("Compile and save page"), Result.bSuccess && Result.bCompiled && Result.bSaved))
	{
		for (const FAutoBlueprintDiagnostic& Diagnostic : Result.Diagnostics)
		{
			AddInfo(Diagnostic.JsonPath + TEXT(" ") + Diagnostic.Message);
		}

		return false;
	}

	const FString EntryPackage = Directory + TEXT("WBP_Row");
	TArray<UPackage*> Packages = { FindPackage(nullptr, *Result.CreatedPackageName), FindPackage(nullptr, *EntryPackage) };

	if (!TestFalse(TEXT("Packages exist before unload"), Packages.Contains(nullptr))
		|| !TestTrue(TEXT("Unload page and entry"), UPackageTools::UnloadPackages(Packages))
		|| !TestNull(TEXT("Entry absent before reload"), FindPackage(nullptr, *EntryPackage)))
	{
		return false;
	}

	TStrongObjectPtr<UWidgetBlueprint> Blueprint(LoadObject<UWidgetBlueprint>(nullptr, *Result.TargetAssetPath));
	UWorld* World = GEditor->GetEditorWorldContext().World();

	if (!TestTrue(TEXT("Loading only the page loads its entry dependency"), Blueprint.IsValid() && World && FindPackage(nullptr, *EntryPackage)))
	{
		return false;
	}

	TStrongObjectPtr<UUserWidget> Page(CreateWidget<UUserWidget>(World, TSubclassOf<UUserWidget>(Blueprint->GeneratedClass.Get())));

	if (!TestNotNull(TEXT("Instantiate reloaded page"), Page.Get()))
	{
		return false;
	}

	UListView* Rows = Cast<UListView>(Page->GetWidgetFromName(TEXT("Rows")));
	UTileView* Tiles = Cast<UTileView>(Page->GetWidgetFromName(TEXT("Tiles")));
	UTreeView* Tree = Cast<UTreeView>(Page->GetWidgetFromName(TEXT("Branches")));
	UDynamicEntryBox* Box = Cast<UDynamicEntryBox>(Page->GetWidgetFromName(TEXT("Badges")));

	if (!TestTrue(TEXT("All native controls instantiated"), Rows && Tiles && Tree && Box))
	{
		return false;
	}

	UClass* Entry = Rows->GetEntryWidgetClass().Get();

	if (!TestTrue(TEXT("Same serialized generated class on all four controls"), Entry && Entry->GetPathName() == EntryPackage + TEXT(".WBP_Row_C")
		&& Entry == Tiles->GetEntryWidgetClass().Get() && Entry == Tree->GetEntryWidgetClass().Get() && Entry == Box->GetEntryWidgetClass().Get()))
	{
		return false;
	}

	TestTrue(TEXT("Saved selection, spacing and tile geometry"), Rows->GetSelectionMode() == ESelectionMode::Multi
		&& Rows->GetVerticalEntrySpacing() == 3 && Tiles->GetEntryWidth() == 105 && Tiles->GetEntryHeight() == 44
		&& Tiles->GetOrientation() == Orient_Horizontal && Box->GetEntrySpacing() == FVector2D(6, 4));

	const FStructProperty* Style = FindFProperty<FStructProperty>(Rows->GetClass(), TEXT("WidgetStyle"));

	TestTrue(TEXT("List background color survives save and reload"), Style && Style->Struct == FTableViewStyle::StaticStruct()
		&& Style->ContainerPtrToValuePtr<FTableViewStyle>(Rows)->BackgroundBrush.TintColor.GetSpecifiedColor().Equals(FLinearColor(0.03f, 0.09f, 0.15f, 1.f)));

	const TSharedRef<SWidget> SlatePage = Page->TakeWidget();
	UCurveFloat* Item = NewObject<UCurveFloat>(Page.Get());

	TestTrue(TEXT("Runtime views start empty"), Rows->GetNumItems() == 0 && Tiles->GetNumItems() == 0 && Tree->GetNumItems() == 0 && Box->GetNumEntries() == 0);
	Rows->AddItem(Item);
	Tiles->AddItem(Item);
	Tree->AddItem(Item);
	TestTrue(TEXT("Runtime data sources accept UObjects"), Rows->GetItemAt(0) == Item && Tiles->GetItemAt(0) == Item && Tree->GetItemAt(0) == Item);
	Rows->RemoveItem(Item);
	TestTrue(TEXT("Removing from one source preserves other sources"), Rows->GetNumItems() == 0 && Tiles->GetNumItems() == 1);

	UUserWidget* Badge = Box->CreateEntry<UUserWidget>();

	TestTrue(TEXT("Dynamic box creates configured class"), Badge && Badge->GetClass() == Entry && Box->GetNumEntries() == 1);
	Box->Reset(false);
	TestTrue(TEXT("Reset clears active entries"), Box->GetNumEntries() == 0);
	TestTrue(TEXT("Can create again after reset"), Box->CreateEntry<UUserWidget>() && Box->GetNumEntries() == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintP10InvalidTest, "AutoBlueprint.P10.EntryPreflight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintP10InvalidTest::RunTest(const FString& Parameters)
{
	const FString Directory = AutoBlueprintP10Tests::UniqueDirectory();
	const FString Target = Directory + TEXT("WBP_Invalid");
	const FString PlainEntry = Directory + TEXT("WBP_Row.WBP_Row_C");

	if (!AutoBlueprintP10Tests::MakeEntry(*this, Directory, false))
	{
		return false;
	}

	struct FCase
	{
		const TCHAR* Type;
		FString Entry;
		const TCHAR* Extra;
		const TCHAR* Code;
		const TCHAR* Field;
	};

	const FCase Cases[] =
	{
		{ TEXT("ListView"), PlainEntry, TEXT(""), TEXT("ENTRY_INTERFACE_REQUIRED"), TEXT("$.root.entry_class_path") },
		{ TEXT("TileView"), PlainEntry, TEXT(""), TEXT("ENTRY_INTERFACE_REQUIRED"), TEXT("$.root.entry_class_path") },
		{ TEXT("TreeView"), PlainEntry, TEXT(""), TEXT("ENTRY_INTERFACE_REQUIRED"), TEXT("$.root.entry_class_path") },
		{ TEXT("DynamicEntryBox"), Target + TEXT(".WBP_Invalid_C"), TEXT(""), TEXT("CIRCULAR_WIDGET_REFERENCE"), TEXT("$.root.entry_class_path") },
		{ TEXT("ListView"), Directory + TEXT("Missing.Missing_C"), TEXT(""), TEXT("WIDGET_CLASS_NOT_SAVED"), TEXT("$.root.entry_class_path") },
		{ TEXT("ListView"), PlainEntry, TEXT(",\"children\":[{\"type\":\"Spacer\",\"name\":\"StaticRow\",\"is_variable\":false}]"), TEXT("INVALID_CHILD_COUNT"), TEXT("$.root.children") },
		{ TEXT("TileView"), PlainEntry, TEXT(",\"properties\":{\"entry_width\":0}"), TEXT("INVALID_VALUE"), TEXT("$.root.properties.entry_width") },
	};

	const TCHAR Format[] = TEXT("{\"schema_version\":1,\"design\":{\"width\":320,\"height\":200},\"asset\":{\"package_path\":\"%s\"},")
		TEXT("\"root\":{\"name\":\"Entries\",\"is_variable\":true,\"type\":\"%s\",\"entry_class_path\":\"%s\"%s}}");

	for (const FCase& Case : Cases)
	{
		const FString Json = FString::Printf(Format, *Target, Case.Type, *Case.Entry, Case.Extra);
		const auto Result = UAutoBlueprintLibrary::BuildWidgetBlueprint(Json, FAutoBlueprintBuildOptions());
		const bool bLocated = Result.Diagnostics.ContainsByPredicate([&Case](const FAutoBlueprintDiagnostic& Diagnostic)
		{
			return Diagnostic.Code == Case.Code && Diagnostic.JsonPath == Case.Field;
		});

		TestTrue(Case.Code, bLocated && !Result.bAssetCreated && !Result.bSuccess);
		TestNull(TEXT("Invalid target absent from memory"), FindPackage(nullptr, *Target));
		TestFalse(TEXT("Invalid target absent from disk"), FPackageName::DoesPackageExist(Target));
	}

	const FString BoxJson = FString::Printf(Format, *Target, TEXT("DynamicEntryBox"), *PlainEntry, TEXT(""));
	const auto Result = UAutoBlueprintLibrary::BuildWidgetBlueprint(BoxJson, FAutoBlueprintBuildOptions());

	return TestTrue(TEXT("Dynamic entry box accepts a plain UserWidget"), Result.bSuccess);
}

#endif
