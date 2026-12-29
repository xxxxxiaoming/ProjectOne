#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AutoBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Styling/StyleColors.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ProgressBar.h"
#include "Components/VerticalBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "HAL/FileManager.h"
#include "Layout/LayoutValidation.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"
#include "WidgetBlueprint.h"
#include "Writeback/LayoutWriteback.h"
#include "Widgets/Layout/Anchors.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintLayoutWritebackTest,
	"AutoBlueprint.LayoutWriteback.RoundTrip", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintLayoutWritebackTest::RunTest(const FString& Parameters)
{
	const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Package = TEXT("/Game/UI/AutoBlueprintTests/WBP_Writeback_") + Id;
	const FString Relative = TEXT("UIBlueprintLayouts/test_writeback_") + Id + TEXT(".json");
	const FString Full = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Relative);
	const FString Source = FString::Printf(TEXT(R"json({
		"schema_version":1,"asset":{"package_path":"%s"},"design":{"width":512,"height":256},
		"root":{"type":"CanvasPanel","name":"Page","is_variable":false,"children":[
		{"type":"SizeBox","name":"Frame","is_variable":false,"slot":{"type":"Canvas"},"properties":{"width_override":42},
		"children":[{"type":"TextBlock","name":"Caption","is_variable":false,
		"slot":{"type":"SizeBox"},"properties":{"text":"Keep me","font_size":24}}]}]}})json"), *Package);
	IFileManager& Files = IFileManager::Get();

	if (!Files.MakeDirectory(*FPaths::GetPath(Full), true) || !FFileHelper::SaveStringToFile(Source, *Full))
	{
		AddError(TEXT("Cannot create unique writeback fixture."));
		return false;
	}

	ON_SCOPE_EXIT
	{
		Files.Delete(*Full, false, true);
	};

	FAutoBlueprintBuildOptions Options;

	Options.bSave = false;
	Options.bWriteReport = false;
	const FAutoBlueprintBuildResult Result = UAutoBlueprintLibrary::BuildFromLayoutFile(Relative, Options);
	UWidgetBlueprint* Blueprint = FindObject<UWidgetBlueprint>(nullptr, *Result.TargetAssetPath);

	if (!TestNotNull(TEXT("Generated blueprint"), Blueprint))
	{
		return false;
	}

	ON_SCOPE_EXIT
	{
		Blueprint->ClearFlags(RF_Standalone);
		Blueprint->GetOutermost()->SetDirtyFlag(false);
	};

	if (!TestTrue(TEXT("Compiled with source binding"), Result.bCompiled && AutoBlueprint::GetBoundLayoutSource(*Blueprint) == Relative))
	{
		return false;
	}

	USizeBox* Frame = Cast<USizeBox>(Blueprint->WidgetTree->FindWidget(TEXT("Frame")));
	UTextBlock* Caption = Cast<UTextBlock>(Blueprint->WidgetTree->FindWidget(TEXT("Caption")));

	if (!TestNotNull(TEXT("SizeBox template"), Frame) || !TestNotNull(TEXT("Text template"), Caption))
	{
		return false;
	}

	UCanvasPanelSlot* Slot = Cast<UCanvasPanelSlot>(Frame->Slot);

	if (!TestNotNull(TEXT("Canvas slot"), Slot))
	{
		return false;
	}

	Slot->SetAnchors(FAnchors(0, 0, 1, 0));
	Slot->SetOffsets(FMargin(9, 8, -7, 40));

	FSlateFontInfo Font = Caption->GetFont();

	Font.Size = 32.25f;
	Caption->SetFont(Font);
	Frame->ClearWidthOverride();
	Frame->SetHeightOverride(0);

	FString Error;
	FString Json;
	FAutoBlueprintValidationResult Validation;
	TSharedPtr<FJsonObject> Candidate;

	TestFalse(TEXT("Unsaved edits are rejected"), AutoBlueprint::OverwriteBoundLayout(*Blueprint, Relative, Error));
	// Exercise the writer in isolation. The editor acceptance cases cover the actual save and dialog.
	Blueprint->GetOutermost()->SetDirtyFlag(false);
	if (!TestTrue(TEXT("Confirmed overwrite"), AutoBlueprint::OverwriteBoundLayout(*Blueprint, Relative, Error))
		|| !FFileHelper::LoadFileToString(Json, *Full) || !AutoBlueprint::ParseLayoutDocument(Json, Candidate, Validation))
	{
		AddError(Error);
		return false;
	}

	const TSharedPtr<FJsonObject> Root = Candidate->GetObjectField(TEXT("root"));
	const TSharedPtr<FJsonObject> FrameNode = Root->GetArrayField(TEXT("children"))[0]->AsObject();
	const TSharedPtr<FJsonObject> Props = FrameNode->GetObjectField(TEXT("properties"));
	const TSharedPtr<FJsonObject> Text = FrameNode->GetArrayField(TEXT("children"))[0]->AsObject()->GetObjectField(TEXT("properties"));

	TestTrue(TEXT("Stretched-axis trailing offset"), FrameNode->GetObjectField(TEXT("slot"))->GetArrayField(TEXT("offsets"))[2]->AsNumber() == -7);
	TestFalse(TEXT("Cleared override removed"), Props->HasField(TEXT("width_override")));
	TestTrue(TEXT("Explicit zero kept"), Props->HasField(TEXT("height_override")) && Props->GetNumberField(TEXT("height_override")) == 0);
	TestTrue(TEXT("Font and authored text"), Text->GetNumberField(TEXT("font_size")) == 32.25 && Text->GetStringField(TEXT("text")) == TEXT("Keep me"));
	TestTrue(TEXT("Current visibility exported"), Text->GetStringField(TEXT("visibility")) == TEXT("Visible"));
	TestFalse(TEXT("Example directory excluded"), AutoBlueprint::IsWritableLayoutPath(TEXT("Plugins/AutoBlueprint/Examples/test.json")));
	TestFalse(TEXT("Traversal excluded"), AutoBlueprint::IsWritableLayoutPath(TEXT("UIBlueprintLayouts/../test.json")));

	Slot->SetAnchors(FAnchors(0, 0, 0, 0));
	Slot->SetOffsets(FMargin(9, 8, -7, 40));
	TestFalse(TEXT("Negative fixed width rejected"), AutoBlueprint::OverwriteBoundLayout(*Blueprint, Relative, Error));
	TestTrue(TEXT("Locate fixed width"), Error.Contains(TEXT("Page/Frame")) && Error.Contains(TEXT("Offsets")));
	Slot->SetOffsets(FMargin(9, 8, 70, 40));

	UWidgetTree* Tree = Blueprint->WidgetTree;
	UCanvasPanel* Page = CastChecked<UCanvasPanel>(Tree->RootWidget);
	UVerticalBox* Column = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Column"));
	UTextBlock* Added = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("NewText"));

	Frame->RemoveChild(Caption);
	Page->AddChild(Column);
	Column->AddChild(Added);
	Column->AddChild(Caption);
	Caption->Rename(TEXT("Price"), Tree, REN_DontCreateRedirectors);
	Caption->SetText(FText::AsCultureInvariant(TEXT("Updated")));
	Caption->SetColorAndOpacity(FSlateColor(FLinearColor::Red));

	auto WriteAndRead = [&]()
	{
		Blueprint->GetOutermost()->SetDirtyFlag(false);
		if (!AutoBlueprint::OverwriteBoundLayout(*Blueprint, Relative, Error)
			|| !FFileHelper::LoadFileToString(Json, *Full) || !AutoBlueprint::ParseLayoutDocument(Json, Candidate, Validation))
		{
			AddError(Error);
			return false;
		}

		return true;
	};

	if (!WriteAndRead())
	{
		return false;
	}

	TestTrue(TEXT("New container and moved label"), Json.Contains(TEXT("Column")) && Json.Contains(TEXT("VerticalBox"))
		&& Json.Contains(TEXT("Updated")) && Json.Find(TEXT("NewText")) < Json.Find(TEXT("Price")));

	Page->RemoveChild(Frame);
	Column->RemoveChild(Added);
	Column->AddChild(Added);

	if (!WriteAndRead())
	{
		return false;
	}

	TestTrue(TEXT("Removal and new order"), !Json.Contains(TEXT("Frame")) && Json.Find(TEXT("Price")) < Json.Find(TEXT("NewText")));
	TestTrue(TEXT("Original target and design"), Candidate->GetObjectField(TEXT("asset"))->GetStringField(TEXT("package_path")) == Package
		&& Candidate->GetObjectField(TEXT("design"))->GetNumberField(TEXT("width")) == 512);

	TArray<uint8> Before;
	TArray<uint8> After;

	if (!FFileHelper::LoadFileToArray(Before, *Full))
	{
		return false;
	}

	UButton* Native = Tree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("NativeButton"));

	Page->AddChild(Native);
	if (!TestTrue(TEXT("Plain button inherits defaults"), WriteAndRead()))
	{
		return false;
	}

	FButtonStyle Modified = Native->GetStyle();

	Modified.Normal.TintColor = FSlateColor(FLinearColor::Red);
	Native->SetStyle(Modified);
	if (!TestTrue(TEXT("Single state inherits remaining defaults"), WriteAndRead()) || !FFileHelper::LoadFileToArray(Before, *Full))
	{
		return false;
	}

	Modified.Normal.TintColor = FSlateColor(EStyleColor::Panel);
	Native->SetStyle(Modified);
	Blueprint->GetOutermost()->SetDirtyFlag(false);
	TestFalse(TEXT("Reject table on bound button"), AutoBlueprint::OverwriteBoundLayout(*Blueprint, Relative, Error));
	TestTrue(TEXT("Bound source intact"), Error.Contains(TEXT("UNSUPPORTED_COLOR_TABLE"))
		&& FFileHelper::LoadFileToArray(After, *Full) && After == Before);
	Page->RemoveChild(Native);

	const FString Legacy = Source.Replace(TEXT("\"width_override\":42"), TEXT("\"brush\":{\"tint\":{\"color_table\":\"Panel\"}}"))
		.Replace(TEXT("\"SizeBox\""), TEXT("\"Border\""));
	TArray<uint8> LegacyBytes;

	if (!FFileHelper::SaveStringToFile(Legacy, *Full) || !FFileHelper::LoadFileToArray(LegacyBytes, *Full))
	{
		return false;
	}

	Blueprint->GetOutermost()->SetDirtyFlag(false);
	TestFalse(TEXT("Block legacy source even after widget removal"), AutoBlueprint::OverwriteBoundLayout(*Blueprint, Relative, Error));
	TestTrue(TEXT("Legacy bytes intact"), Error.Contains(TEXT("UNSUPPORTED_COLOR_TABLE"))
		&& FFileHelper::LoadFileToArray(After, *Full) && After == LegacyBytes);
	if (!FFileHelper::SaveArrayToFile(Before, *Full))
	{
		return false;
	}

	Font.OutlineSettings.OutlineSize = 3;
	Caption->SetFont(Font);
	Blueprint->GetOutermost()->SetDirtyFlag(false);
	TestFalse(TEXT("Reject unsupported outline"), AutoBlueprint::OverwriteBoundLayout(*Blueprint, Relative, Error));
	TestTrue(TEXT("Locate outline"), Error.Contains(TEXT("Page/Column/Price")) && Error.Contains(TEXT("OutlineSettings")));
	TestTrue(TEXT("Outline preserves source bytes"), FFileHelper::LoadFileToArray(After, *Full) && After == Before);

	Font.OutlineSettings.OutlineSize = 0;
	Caption->SetFont(Font);
	Column->AddChild(Tree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("Progress")));
	Blueprint->GetOutermost()->SetDirtyFlag(false);
	TestFalse(TEXT("Reject unsupported widget"), AutoBlueprint::OverwriteBoundLayout(*Blueprint, Relative, Error));
	TestTrue(TEXT("Locate unsupported widget"), Error.Contains(TEXT("Page/Column/Progress")) && Error.Contains(TEXT("ProgressBar")));
	TestTrue(TEXT("Unsupported widget preserves source bytes"), FFileHelper::LoadFileToArray(After, *Full) && After == Before);
	return true;
}

#endif
