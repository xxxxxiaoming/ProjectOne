#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Assets/WidgetBlueprintWriter.h"
#include "AutoBlueprintLibrary.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Styling/StyleColors.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "HAL/FileManager.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Layout/LayoutValidation.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "WidgetBlueprint.h"
#include "AssetIndex/ComponentMetadata.h"
#include "Writeback/LayoutExport.h"
#include "Writeback/LayoutWriteback.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintLayoutExportTest,
	"AutoBlueprint.LayoutWriteback.ExportNewLayout", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintLayoutExportTest::RunTest(const FString& Parameters)
{
	const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Name = TEXT("WBP_Manual_") + Id;
	const FString SourcePath = TEXT("/Game/UI/AutoBlueprintTests/") + Name;
	const FString Target = SourcePath + TEXT("_Copy");
	const FString Relative = TEXT("UIBlueprintLayouts/") + Name + TEXT(".layout.json");
	const FString Full = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Relative);
	IFileManager& Files = IFileManager::Get();

	// Construct a Designer template without going through a layout file or the generator.
	TStrongObjectPtr<UPackage> Package(CreatePackage(*SourcePath));
	TStrongObjectPtr<UWidgetBlueprint> Source(Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UUserWidget::StaticClass(), Package.Get(), FName(*Name), BPTYPE_Normal, UWidgetBlueprint::StaticClass(),
		UWidgetBlueprintGeneratedClass::StaticClass(), FName(TEXT("AutoBlueprintExportTest")))));

	if (!TestNotNull(TEXT("Manual blueprint"), Source.Get()) || Files.FileExists(*Full))
	{
		return false;
	}

	ON_SCOPE_EXIT
	{
		Files.Delete(*Full, false, true);
		Source->ClearFlags(RF_Standalone);
		Package->SetDirtyFlag(false);
	};

	if (!Source->WidgetTree)
	{
		Source->WidgetTree = NewObject<UWidgetTree>(Source.Get(), TEXT("WidgetTree"), RF_Transactional);
	}

	UWidgetTree* Tree = Source->WidgetTree;
	UCanvasPanel* Page = Tree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Page"));
	UTextBlock* Label = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Title"));
	const FVector2D Custom(960, 640);
	const FVector2D Manual(800, 600);

	Tree->RootWidget = Page;
	Label->bIsVariable = true;
	Label->SetText(FText::AsCultureInvariant(TEXT("Manual title")));
	Page->AddChildToCanvas(Label)->SetPosition(FVector2D(34, 56));

	if (!TestTrue(TEXT("Compile manual blueprint"), AutoBlueprint::CompileAndSaveWidgetBlueprint(*Source.Get(), false, &Custom).bCompiled))
	{
		return false;
	}

	UUserWidget* Defaults = CastChecked<UUserWidget>(Source->GeneratedClass->GetDefaultObject());
	FString Error;
	FString Json;
	FString Candidate;

	Defaults->DesignSizeMode = EDesignPreviewSizeMode::Desired;
	TestFalse(TEXT("Manual size required"), AutoBlueprint::ExportNewLayout(*Source.Get(), Relative, Target, FVector2D::ZeroVector, Error));
	TestFalse(TEXT("Reject invalid size"), AutoBlueprint::ExportNewLayout(*Source.Get(), Relative, Target, FVector2D(1, 16385), Error));
	TestFalse(TEXT("Reject traversal"), AutoBlueprint::ExportNewLayout(*Source.Get(), TEXT("UIBlueprintLayouts/../") + Name + TEXT(".json"), Target, Manual, Error));
	TestFalse(TEXT("Reject existing package"), AutoBlueprint::ExportNewLayout(*Source.Get(), Relative, SourcePath, Manual, Error));
	TestFalse(TEXT("Reject invalid package"), AutoBlueprint::ExportNewLayout(*Source.Get(), Relative, TEXT("/Game/Other/WBP_Test"), Manual, Error));

	UButton* Explicit = Tree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ExplicitTable"));
	FButtonStyle ExplicitStyle = Explicit->GetStyle();

	ExplicitStyle.Hovered.OutlineSettings.Color = FSlateColor(EStyleColor::Panel);
	Explicit->SetStyle(ExplicitStyle);
	Page->AddChild(Explicit);
	Package->SetDirtyFlag(false);
	TestFalse(TEXT("Reject table outline"), AutoBlueprint::ExportNewLayout(*Source.Get(), Relative, Target, Manual, Error));
	TestTrue(TEXT("Identify outline"), Error.Contains(TEXT("ExplicitTable")) && Error.Contains(TEXT("hovered.outline_settings.color")));
	TestFalse(TEXT("No partial layout"), Files.FileExists(*Full));
	TestFalse(TEXT("Source stays clean"), Package->IsDirty());
	Page->RemoveChild(Explicit);

	UProgressBar* Progress = Tree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("UnsupportedProgress"));

	Page->AddChild(Progress);
	TestFalse(TEXT("Reject unsupported tree"), AutoBlueprint::ExportNewLayout(*Source.Get(), Relative, Target, Manual, Error));
	TestTrue(TEXT("Locate unsupported widget"), Error.Contains(TEXT("UnsupportedProgress")));
	Page->RemoveChild(Progress);
	TestFalse(TEXT("No file on validation failure"), Files.FileExists(*Full));

	AutoBlueprint::AssetIndex::SetDescription(*Source.Get(), TEXT("Test export"), { TEXT("Confirm"), TEXT("Test") });
	AutoBlueprint::AssetIndex::SetReusable(*Source.Get(), true);

	Package->SetDirtyFlag(false);
	if (!AutoBlueprint::ExportNewLayout(*Source.Get(), Relative, Target, Manual, Error))
	{
		AddError(Error);
		return false;
	}

	AutoBlueprint::FLayoutSpec Layout;

	TestTrue(TEXT("Manual dimensions and new target"), FFileHelper::LoadFileToString(Json, *Full)
		&& AutoBlueprint::ValidateLayoutJson(Json, Layout).bValid && Layout.DesignSize == Manual && Layout.PackagePath == Target);
	TestTrue(TEXT("Export contains definition metadata only"), Layout.Description.IsSet() && Layout.Description.GetValue() == TEXT("Test export")
		&& Layout.Tags.IsSet() && Layout.Tags.GetValue().Num() == 2 && !Json.Contains(TEXT("is_reusable")));
	TestTrue(TEXT("No implicit binding or dirtying"), AutoBlueprint::GetBoundLayoutSource(*Source.Get()).IsEmpty() && !Package->IsDirty());
	TestNull(TEXT("Export creates no target package"), FindPackage(nullptr, *Target));

	TArray<uint8> Before;
	TArray<uint8> After;

	Defaults->DesignSizeMode = EDesignPreviewSizeMode::CustomOnScreen;
	TestTrue(TEXT("Custom on screen uses Designer size"), AutoBlueprint::CustomLayoutSize(*Source.Get()) == Custom);
	TestTrue(TEXT("Capture first export"), FFileHelper::LoadFileToArray(Before, *Full));
	TestFalse(TEXT("Existing file refused"), AutoBlueprint::ExportNewLayout(*Source.Get(), Relative, Target, Manual, Error));
	TestTrue(TEXT("Existing bytes preserved"), FFileHelper::LoadFileToArray(After, *Full) && Before == After);

	Defaults->DesignSizeMode = EDesignPreviewSizeMode::Custom;
	if (!Files.Delete(*Full) || !AutoBlueprint::ExportNewLayout(*Source.Get(), Relative, Target, Manual, Error))
	{
		AddError(TEXT("Custom export failed. ") + Error);
		return false;
	}

	FAutoBlueprintBuildOptions Options;

	Options.bSave = false;
	Options.bWriteReport = false;

	const FAutoBlueprintGenerationResult Generated = UAutoBlueprintLibrary::GenerateFromLayoutFile(Relative, Options);
	UWidgetBlueprint* Copy = FindObject<UWidgetBlueprint>(nullptr, *Generated.Widget.TargetAssetPath);

	if (!TestNotNull(TEXT("Regenerated asset"), Copy))
	{
		return false;
	}

	ON_SCOPE_EXIT
	{
		Copy->ClearFlags(RF_Standalone);
		Copy->GetOutermost()->SetDirtyFlag(false);
	};

	if (!TestTrue(TEXT("Regenerated and compiled"), Generated.bSuccess && Generated.Widget.bCompiled && Copy->WidgetTree))
	{
		return false;
	}

	const UTextBlock* CopyLabel = Cast<UTextBlock>(Copy->WidgetTree->FindWidget(TEXT("Title")));
	const UCanvasPanelSlot* CopySlot = CopyLabel ? Cast<UCanvasPanelSlot>(CopyLabel->Slot) : nullptr;

	AutoBlueprint::AssetIndex::FComponentMetadata Info;

	TestTrue(TEXT("Generated copy receives description and tags"), AutoBlueprint::AssetIndex::ReadComponentMetadata(*Copy, Info)
		&& Info.Description == TEXT("Test export") && Info.Tags.Num() == 2 && !Info.bReusable);
	TestTrue(TEXT("Designer size wins"), AutoBlueprint::CustomLayoutSize(*Copy) == Custom);
	TestTrue(TEXT("Restored child, text, variable and position"), CopyLabel && CopyLabel->bIsVariable
		&& CopyLabel->GetText().ToString() == TEXT("Manual title") && CopySlot && CopySlot->GetPosition() == FVector2D(34, 56));
	TestTrue(TEXT("Generated copy bound to export"), AutoBlueprint::GetBoundLayoutSource(*Copy) == Relative);
	TestFalse(TEXT("Already bound source refused"), AutoBlueprint::ExportNewLayout(*Copy, Relative, Target, Manual, Error));

	TestFalse(TEXT("Default binding still requires matching package"),
		AutoBlueprint::PrepareLayoutWriteback(*Source.Get(), Relative, Candidate, Error));
	TestTrue(TEXT("Explicit target matches export"),
		AutoBlueprint::PrepareLayoutWriteback(*Source.Get(), Relative, Candidate, Error, Target));
	AutoBlueprint::AssetIndex::SetDescription(*Source.Get(), FString(), {});
	AutoBlueprint::BindLayoutSource(*Source.Get(), Relative, Target);
	Package->SetDirtyFlag(false);
	TestTrue(TEXT("Source writes back to explicit target"), AutoBlueprint::OverwriteBoundLayout(*Source.Get(), Relative, Error));
	TestTrue(TEXT("Export target preserved"), FFileHelper::LoadFileToString(Json, *Full) && Json.Contains(Target));

	TestTrue(TEXT("Clearing metadata removes both layout fields"), !Json.Contains(TEXT("\"description\"")) && !Json.Contains(TEXT("\"tags\"")));

	const FString Edited = Json.Replace(*Target, *SourcePath, ESearchCase::CaseSensitive);

	if (!TestTrue(TEXT("Simulate retargeting in the file"), Edited != Json && FFileHelper::SaveStringToFile(Edited, *Full)))
	{
		return false;
	}

	TestFalse(TEXT("Reject changed target even when it matches the source"),
		AutoBlueprint::OverwriteBoundLayout(*Source.Get(), Relative, Error));
	TestTrue(TEXT("Retargeted layout untouched"), FFileHelper::LoadFileToString(Json, *Full) && Json.Equals(Edited, ESearchCase::CaseSensitive));

	return true;
}

#endif
