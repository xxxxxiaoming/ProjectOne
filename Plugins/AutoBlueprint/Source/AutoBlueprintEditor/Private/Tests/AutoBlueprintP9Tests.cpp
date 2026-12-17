#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetIndex/ComponentMetadata.h"
#include "AssetIndex/WidgetIndex.h"
#include "Assets/CreateOnlyAssetWriter.h"
#include "AutoBlueprintLibrary.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/NamedSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBoxSlot.h"
#include "Curves/CurveFloat.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Layout/LayoutValidation.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "Modules/ModuleManager.h"
#include "PackageTools.h"
#include "Templates/SubclassOf.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UnLuaModule.h"
#include "WidgetBlueprint.h"

namespace AutoBlueprintP9Tests
{
	FString UniqueDirectory()
	{
		return TEXT("/Game/UI/AutoBlueprintTests/P9_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT("/");
	}

	bool GenerateFixture(FAutomationTestBase& Test, const TCHAR* File, const FString& Directory, FAutoBlueprintBuildResult& Out)
	{
		FString Json;
		FAutoBlueprintValidationResult Read;
		const FString Path = FString(TEXT("Plugins/AutoBlueprint/Examples/")) + File + TEXT(".layout.json");

		if (!Test.TestTrue(TEXT("Read P9 fixture"), AutoBlueprint::ReadLayoutFile(Path, Json, Read)))
		{
			return false;
		}

		Json.ReplaceInline(TEXT("/Game/UI/AutoBlueprintTests/P9/"), *Directory);
		Out = UAutoBlueprintLibrary::GenerateFromLayout(Json, FAutoBlueprintBuildOptions()).Widget;
		for (const FAutoBlueprintDiagnostic& Diagnostic : Out.Diagnostics)
		{
			if (!Out.bSuccess)
			{
				Test.AddInfo(Diagnostic.Code + TEXT(" ") + Diagnostic.JsonPath + TEXT(" ") + Diagnostic.Message);
			}
		}

		return Test.TestTrue(*Path, Out.bSuccess && Out.bCompiled && Out.bSaved);
	}

	UUserWidget* InspectPage(FAutomationTestBase& Test, UUserWidget& Page, const TCHAR* ExpectedCaption)
	{
		UUserWidget* Component = Cast<UUserWidget>(Page.GetWidgetFromName(TEXT("ConfirmAction")));

		if (!Test.TestNotNull(TEXT("Page owns confirm component"), Component))
		{
			return nullptr;
		}

		UNamedSlot* Slot = Cast<UNamedSlot>(Component->GetWidgetFromName(TEXT("Caption")));
		UTextBlock* Caption = Slot ? Cast<UTextBlock>(Slot->GetContent()) : nullptr;

		Test.TestTrue(TEXT("Reference occupies a native page slot"), Component->Slot && Component->Slot->IsA<UVerticalBoxSlot>());
		Test.TestTrue(TEXT("Visible named-slot content"), Caption && Caption->GetText().ToString() == ExpectedCaption);
		return Component;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintP9ReuseTest, "AutoBlueprint.P9.ReuseAfterReload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintP9ReuseTest::RunTest(const FString& Parameters)
{
	const FString Directory = AutoBlueprintP9Tests::UniqueDirectory();
	FAutoBlueprintBuildResult Component;
	FAutoBlueprintBuildResult Cashier;
	FAutoBlueprintBuildResult Settlement;

	if (!AutoBlueprintP9Tests::GenerateFixture(*this, TEXT("p9_confirm"), Directory, Component)
		|| !AutoBlueprintP9Tests::GenerateFixture(*this, TEXT("p9_cashier"), Directory, Cashier)
		|| !AutoBlueprintP9Tests::GenerateFixture(*this, TEXT("p9_settlement"), Directory, Settlement))
	{
		return false;
	}

	TArray<UPackage*> Packages;

	for (const FString& PackageName : { Settlement.CreatedPackageName, Cashier.CreatedPackageName, Component.CreatedPackageName })
	{
		UPackage* Package = FindPackage(nullptr, *PackageName);

		if (!TestNotNull(TEXT("Generated package exists"), Package))
		{
			return false;
		}

		Packages.Add(Package);
	}

	if (!TestTrue(TEXT("Unload component and both consumers"), UPackageTools::UnloadPackages(Packages))
		|| !TestNull(TEXT("Component gone before reload"), FindPackage(nullptr, *Component.CreatedPackageName)))
	{
		return false;
	}

	TStrongObjectPtr<UWidgetBlueprint> FirstBP(LoadObject<UWidgetBlueprint>(nullptr, *Cashier.TargetAssetPath));
	TStrongObjectPtr<UWidgetBlueprint> SecondBP(LoadObject<UWidgetBlueprint>(nullptr, *Settlement.TargetAssetPath));
	UWorld* World = GEditor->GetEditorWorldContext().World();

	if (!TestTrue(TEXT("Both parents load with their hard dependency"), FirstBP.IsValid() && SecondBP.IsValid()
		&& FindPackage(nullptr, *Component.CreatedPackageName) && World))
	{
		return false;
	}

	using namespace AutoBlueprint::AssetIndex;

	UWidgetBlueprint* Button = LoadObject<UWidgetBlueprint>(nullptr, *Component.TargetAssetPath);
	FComponentMetadata Info;
	FIndexRecord Entry;
	TArray<FString> Slots;

	if (!TestTrue(TEXT("Metadata survives reload without opting into reuse"), Button && ReadComponentMetadata(*Button, Info)
		&& !Info.bReusable && Info.Description.Contains(TEXT("Caption")) && Info.Tags.Num() == 2 && Info.Tags[1] == TEXT("Confirm")))
	{
		return false;
	}

	SetReusable(*Button, true);
	TestTrue(TEXT("Reusable component has the generated class, design size and external slot"),
		DescribeWidget(*Button, Entry) && Entry.bReusable && ValidWidgetProperties(Component.TargetAssetPath, Entry)
		&& Entry.WidgetProperties->HasField(TEXT("design_size"))
		&& Entry.WidgetProperties->TryGetStringArrayField(TEXT("named_slots"), Slots) && Slots.Contains(TEXT("Caption")));

	SetReusable(*Button, false);
	TestTrue(TEXT("Unmark retains human metadata"), ReadComponentMetadata(*Button, Info)
		&& !Info.bReusable && Info.Tags.Num() == 2 && Info.Description.Contains(TEXT("Caption")));
	Button->GetOutermost()->SetDirtyFlag(false);

	TStrongObjectPtr<UUserWidget> First(CreateWidget<UUserWidget>(World, TSubclassOf<UUserWidget>(FirstBP->GeneratedClass.Get())));
	TStrongObjectPtr<UUserWidget> Second(CreateWidget<UUserWidget>(World, TSubclassOf<UUserWidget>(SecondBP->GeneratedClass.Get())));

	if (!TestTrue(TEXT("Both parents instantiate"), First.IsValid() && Second.IsValid()))
	{
		return false;
	}

	UUserWidget* A = AutoBlueprintP9Tests::InspectPage(*this, *First.Get(), TEXT("Confirm"));
	UUserWidget* B = AutoBlueprintP9Tests::InspectPage(*this, *Second.Get(), TEXT("Confirm settlement"));

	TestTrue(TEXT("Independent instances of the original generated class"), A && B && A != B && A->GetClass() == B->GetClass()
		&& A->GetClass()->GetPathName() == Component.TargetAssetPath + TEXT("_C"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintPreviewTest, "AutoBlueprint.AssetIndex.Preview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintPreviewTest::RunTest(const FString& Parameters)
{
	using namespace AutoBlueprint::AssetIndex;

	FAutoBlueprintBuildResult Component;

	if (!AutoBlueprintP9Tests::GenerateFixture(*this, TEXT("p9_confirm"), AutoBlueprintP9Tests::UniqueDirectory(), Component))
	{
		return false;
	}

	UWidgetBlueprint* Button = FindObject<UWidgetBlueprint>(nullptr, *Component.TargetAssetPath);

	if (!TestNotNull(TEXT("Saved button"), Button))
	{
		return false;
	}

	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir(), TEXT("AutoBlueprint/Tests")) / FGuid::NewGuid().ToString();
	const FString File = Directory / TEXT("Preview.png");
	IFileManager& Files = IFileManager::Get();
	const bool bLuaActive = IUnLuaModule::Get().IsActive();

	ON_SCOPE_EXIT
	{
		Files.DeleteDirectory(*Directory, false, true);
	};

	if (!FApp::CanEverRender() || bLuaActive)
	{
		TestFalse(TEXT("Skip rendering without RHI or during game Lua"), RenderPreviewFile(*Button, File));
		TestFalse(TEXT("No placeholder created"), Files.FileExists(*File));
		return true;
	}

	TArray<uint8> Bytes;
	IImageWrapperModule& Images = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const auto Image = Images.CreateImageWrapper(EImageFormat::PNG);

	if (!TestTrue(TEXT("Render Designer PNG"), RenderPreviewFile(*Button, File)
		&& FFileHelper::LoadFileToArray(Bytes, *File) && Image.IsValid() && Image->SetCompressed(Bytes.GetData(), Bytes.Num())))
	{
		return false;
	}

	TestTrue(TEXT("Uses custom design dimensions"), Image->GetWidth() == 440 && Image->GetHeight() == 200);
	TestFalse(TEXT("Preview does not dirty the asset"), Button->GetOutermost()->IsDirty());
	TestTrue(TEXT("Game Lua activation unchanged"), IUnLuaModule::Get().IsActive() == bLuaActive);

	const FDateTime Stamp = Files.GetTimeStamp(*File);

	TestTrue(TEXT("Same pixels keep the original PNG"), RenderPreviewFile(*Button, File) && Files.GetTimeStamp(*File) == Stamp);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintP9InvalidTest, "AutoBlueprint.P9.ReferencesRejectBeforeWrites",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintP9InvalidTest::RunTest(const FString& Parameters)
{
	const FString Directory = AutoBlueprintP9Tests::UniqueDirectory();
	FAutoBlueprintBuildResult Component;

	if (!AutoBlueprintP9Tests::GenerateFixture(*this, TEXT("p9_confirm"), Directory, Component))
	{
		return false;
	}

	const FString CurvePackage = Directory + TEXT("Curve");
	UPackage* CurveOuter = CreatePackage(*CurvePackage);
	UCurveFloat* Curve = NewObject<UCurveFloat>(CurveOuter, TEXT("Curve"), RF_Public | RF_Standalone);
	FString Code;
	FString Message;

	if (!TestTrue(TEXT("Save a real non-widget asset"), AutoBlueprint::SaveCreatedAsset(*Curve, Code, Message)))
	{
		return false;
	}

	const FString Target = Directory + TEXT("WBP_Invalid");
	const FString ValidClass = Component.TargetAssetPath + TEXT("_C");
	const FString Child = TEXT("{\"name\":\"Label\",\"type\":\"TextBlock\",\"is_variable\":false,\"slot\":{\"type\":\"UserWidget\",\"name\":\"Caption\"}}");
	struct FCase
	{
		FString Path;
		FString Children;
		const TCHAR* Code;
		const TCHAR* Location;
		bool bDirtyComponent = false;
	};

	const FCase Cases[] =
	{
		{ CurvePackage + TEXT(".Curve_C"), TEXT(""), TEXT("INVALID_WIDGET_CLASS"), TEXT("$.root.class_path") },
		{ Component.TargetAssetPath, TEXT(""), TEXT("INVALID_WIDGET_CLASS_PATH"), TEXT("$.root.class_path") },
		{ TEXT("/Engine/Test.Test_C"), TEXT(""), TEXT("INVALID_WIDGET_CLASS_PATH"), TEXT("$.root.class_path") },
		{ Target + TEXT(".WBP_Invalid_C"), TEXT(""), TEXT("CIRCULAR_WIDGET_REFERENCE"), TEXT("$.root.class_path") },
		{ Directory + TEXT("Missing.Missing_C"), TEXT(""), TEXT("WIDGET_CLASS_NOT_SAVED"), TEXT("$.root.class_path") },
		{ ValidClass, TEXT(""), TEXT("WIDGET_CLASS_NOT_READY"), TEXT("$.root.class_path"), true },
		{ ValidClass, Child.Replace(TEXT("Caption"), TEXT("Unknown")), TEXT("UNKNOWN_NAMED_SLOT"), TEXT("$.root.children[0].slot.name") },
		{ ValidClass, Child + TEXT(",") + Child.Replace(TEXT("Label"), TEXT("Other")), TEXT("DUPLICATE_NAMED_SLOT"), TEXT("$.root.children[1].slot.name") }
	};

	FAutoBlueprintBuildOptions Options;

	UPackage* SourcePackage = FindPackage(nullptr, *Component.CreatedPackageName);

	if (!TestNotNull(TEXT("Component fixture package"), SourcePackage))
	{
		return false;
	}

	Options.bWriteReport = false;
	for (const FCase& Case : Cases)
	{
		const FString Json = FString::Printf(TEXT("{\"schema_version\":1,\"asset\":{\"package_path\":\"%s\"},\"design\":{\"width\":100,\"height\":100},")
			TEXT("\"root\":{\"name\":\"Component\",\"type\":\"UserWidget\",\"is_variable\":true,\"class_path\":\"%s\",\"children\":[%s]}}"),
			*Target, *Case.Path, *Case.Children);
		if (Case.bDirtyComponent)
		{
			SourcePackage->SetDirtyFlag(true);
		}

		const FAutoBlueprintBuildResult Result = UAutoBlueprintLibrary::BuildWidgetBlueprint(Json, Options);
		const bool bLocated = Result.Diagnostics.ContainsByPredicate([&Case](const FAutoBlueprintDiagnostic& Entry)
		{
			return Entry.Code == Case.Code && Entry.JsonPath == Case.Location;
		});

		if (Case.bDirtyComponent)
		{
			TestTrue(TEXT("Validation preserves unsaved changes"), SourcePackage->IsDirty());
			SourcePackage->SetDirtyFlag(false);
		}

		TestTrue(Case.Code, bLocated && !Result.bSuccess && !Result.bAssetCreated);
		TestNull(TEXT("Target absent from memory"), FindPackage(nullptr, *Target));
		TestFalse(TEXT("Target absent from disk"), FPackageName::DoesPackageExist(Target));
	}

	return true;
}

#endif
