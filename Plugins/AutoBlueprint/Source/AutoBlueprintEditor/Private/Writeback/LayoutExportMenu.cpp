#include "Writeback/LayoutExportMenu.h"

#include "AssetIndex/ComponentMenu.h"
#include "AssetRegistry/AssetData.h"
#include "AutoBlueprintEditorContext.h"
#include "AutoBlueprintLog.h"
#include "AutoBlueprintText.h"
#include "ContentBrowserMenuContexts.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/UIAction.h"
#include "Misc/App.h"
#include "Misc/DefaultValueHelper.h"
#include "Misc/MessageDialog.h"
#include "ToolMenus.h"
#include "UObject/StrongObjectPtr.h"
#include "WidgetBlueprint.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"
#include "Writeback/LayoutExport.h"
#include "Writeback/LayoutWriteback.h"

namespace AutoBlueprint::ExportMenu
{
	TSharedRef<SWidget> Field(const TCHAR* Label, const TSharedRef<SEditableTextBox>& Input)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(160)
				[
					SNew(STextBlock).Text(FText::FromString(Label))
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1)
			[
				Input
			];
	}

	void OpenDialog(FAssetData Asset)
	{
		FString Code;
		FString Error;

		if (!CheckEditorContext(Code, Error) || FApp::IsUnattended() || GIsRunningUnattendedScript
			|| !FSlateApplication::IsInitialized() || !FSlateApplication::Get().CanAddModalWindow())
		{
			UE_LOG(LogAutoBlueprint, Warning, TEXT("Cannot open layout export. %s"), *Error);
			return;
		}

		TStrongObjectPtr<UWidgetBlueprint> Source(Cast<UWidgetBlueprint>(Asset.GetAsset()));

		if (!Source.IsValid() || !GetBoundLayoutSource(*Source.Get()).IsEmpty())
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Ui(TEXT("Select one loadable Widget Blueprint without a linked layout."), TEXT("请选择一个可加载且尚未关联布局的 Widget Blueprint。"))));
			return;
		}

		const FString Name = Source->GetName();
		const FVector2D Size = CustomLayoutSize(*Source.Get());
		const bool bCustom = !Size.IsZero();
		const TSharedRef<SEditableTextBox> File = SNew(SEditableTextBox)
			.Text(FText::FromString(Name + TEXT(".layout.json")));
		const TSharedRef<SEditableTextBox> Package = SNew(SEditableTextBox)
			.Text(FText::FromString(TEXT("/Game/UI/") + Name + TEXT("_Copy")));
		const TSharedRef<SEditableTextBox> Width = SNew(SEditableTextBox).IsReadOnly(bCustom)
			.Text(bCustom ? FText::FromString(FString::SanitizeFloat(Size.X)) : FText::GetEmpty());
		const TSharedRef<SEditableTextBox> Height = SNew(SEditableTextBox).IsReadOnly(bCustom)
			.Text(bCustom ? FText::FromString(FString::SanitizeFloat(Size.Y)) : FText::GetEmpty());
		const TSharedRef<STextBlock> Feedback = SNew(STextBlock).WrapTextAt(548);
		const TSharedRef<SWindow> Window = SNew(SWindow)
			.Title(FText::FromString(Ui(TEXT("Export Layout JSON · "), TEXT("导出布局 JSON · ")) + Name))
			.SizingRule(ESizingRule::Autosized).SupportsMaximize(false).SupportsMinimize(false);
		const TWeakPtr<SWindow> WeakWindow = Window;
		const TWeakObjectPtr<UWidgetBlueprint> WeakSource = Source.Get();

		auto Close = [WeakWindow]()
		{
			if (const TSharedPtr<SWindow> Dialog = WeakWindow.Pin())
			{
				Dialog->RequestDestroyWindow();
			}

			return FReply::Handled();
		};

		auto Export = [WeakSource, File, Package, Width, Height, bCustom, Feedback, Close]()
		{
			const FString Relative = TEXT("UIBlueprintLayouts/") + File->GetText().ToString().TrimStartAndEnd();
			const FString Target = Package->GetText().ToString().TrimStartAndEnd();
			FVector2D Manual = FVector2D::ZeroVector;
			FInstanceReport Report;
			FString Failure;

			if (!bCustom && (!FDefaultValueHelper::ParseDouble(Width->GetText().ToString(), Manual.X)
				|| !FDefaultValueHelper::ParseDouble(Height->GetText().ToString(), Manual.Y)))
			{
				Feedback->SetText(FText::FromString(Ui(TEXT("Enter a valid design width and height."), TEXT("请填写有效的设计宽度和高度。"))));
				return FReply::Handled();
			}

			if (!WeakSource.IsValid() || !ExportNewLayout(*WeakSource.Get(), Relative, Target, Manual, Failure, &Report))
			{
				Feedback->SetText(FText::FromString(Failure.IsEmpty() ? FString(Ui(TEXT("The source Blueprint is no longer available."), TEXT("源蓝图已失效。"))) : Failure));
				return FReply::Handled();
			}

			const FString Message = Report.Warnings.IsEmpty()
				? Ui(TEXT("Created "), TEXT("已创建 ")) + Relative
				: Report.Summary(Relative);

			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Message
				+ Ui(TEXT("\nThe source Blueprint association is unchanged."), TEXT("\n源蓝图的关联未改变。"))));
			return Close();
		};

		Window->SetContent(
			SNew(SBox).WidthOverride(590).Padding(18)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
				[
					SNew(STextBlock).WrapTextAt(548).Text(FText::FromString(Ui(TEXT("Create a file from the current widget tree. Choose an unused target package for subsequent generation."), TEXT("从当前控件树创建新文件。目标包名用于后续生成，请填写尚未使用的包名。"))))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
				[
					Field(TEXT("UIBlueprintLayouts/"), File)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
				[
					Field(Ui(TEXT("Target package"), TEXT("目标包名")), Package)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
				[
					SNew(STextBlock).Text(FText::FromString(bCustom ? Ui(TEXT("Using the custom Designer dimensions."), TEXT("已采用 Designer 自定义尺寸。")) : Ui(TEXT("Enter design dimensions (1 to 16384)."), TEXT("请输入设计尺寸（1 到 16384）。"))))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
				[
					Field(Ui(TEXT("Design width"), TEXT("设计宽度")), Width)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
				[
					Field(Ui(TEXT("Design height"), TEXT("设计高度")), Height)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 6)
				[
					Feedback
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(6, 0)
					[
						SNew(SButton).Text(FText::FromString(Ui(TEXT("Cancel"), TEXT("取消")))).OnClicked_Lambda(Close)
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).Text(FText::FromString(Ui(TEXT("Export"), TEXT("导出")))).OnClicked_Lambda(Export)
					]
				]
			]);

		FSlateApplication::Get().AddModalWindow(Window, FSlateApplication::Get().GetActiveTopLevelWindow());
	}

	void AddEntry(FToolMenuSection& Section)
	{
		const auto* Context = Section.FindContext<UContentBrowserAssetContextMenuContext>();

		if (Context && Context->SelectedAssets.Num() == 1)
		{
			AssetIndex::AddComponentActions(Section, Context->SelectedAssets[0]);
			Section.AddMenuEntry(TEXT("AutoBlueprintExportLayout"), FText::FromString(Ui(TEXT("Export Layout JSON…"), TEXT("导出布局 JSON…"))),
				FText::FromString(Ui(TEXT("Export an unlinked Widget Blueprint to a new layout file."), TEXT("将未关联的 Widget Blueprint 导出为新的布局文件。"))), FSlateIcon(),
				FUIAction(FExecuteAction::CreateStatic(&OpenDialog, Context->SelectedAssets[0])));
		}
	}
}

void AutoBlueprint::RegisterLayoutExportMenu(void* Owner)
{
	FToolMenuOwnerScoped ScopedOwner(Owner);
	UToolMenu* Menu = UE::ContentBrowser::ExtendToolMenu_AssetContextMenu(UWidgetBlueprint::StaticClass());

	Menu->AddSection(TEXT("AutoBlueprint"), FText::FromString(TEXT("AutoBlueprint")))
		.AddDynamicEntry(TEXT("AutoBlueprintLayoutActions"), FNewToolMenuSectionDelegate::CreateStatic(&ExportMenu::AddEntry));
}
