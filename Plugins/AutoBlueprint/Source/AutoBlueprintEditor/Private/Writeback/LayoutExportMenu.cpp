#include "Writeback/LayoutExportMenu.h"

#include "AssetRegistry/AssetData.h"
#include "AutoBlueprintEditorContext.h"
#include "AutoBlueprintLog.h"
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
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(TEXT("请选择一个可加载且尚未关联布局的 Widget Blueprint。")));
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
			.Title(FText::FromString(TEXT("导出布局 JSON · ") + Name))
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
			FString Failure;

			if (!bCustom && (!FDefaultValueHelper::ParseDouble(Width->GetText().ToString(), Manual.X)
				|| !FDefaultValueHelper::ParseDouble(Height->GetText().ToString(), Manual.Y)))
			{
				Feedback->SetText(FText::FromString(TEXT("请填写有效的设计宽度和高度。")));
				return FReply::Handled();
			}

			if (!WeakSource.IsValid() || !ExportNewLayout(*WeakSource.Get(), Relative, Target, Manual, Failure))
			{
				Feedback->SetText(FText::FromString(Failure.IsEmpty() ? FString(TEXT("源蓝图已失效。")) : Failure));
				return FReply::Handled();
			}

			UE_LOG(LogAutoBlueprint, Log, TEXT("Exported %s to %s (target %s)"), *WeakSource->GetPathName(), *Relative, *Target);
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(TEXT("已创建 ") + Relative + TEXT("\n源蓝图的关联未改变。")));
			return Close();
		};

		Window->SetContent(
			SNew(SBox).WidthOverride(590).Padding(18)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
				[
					SNew(STextBlock).WrapTextAt(548).Text(FText::FromString(TEXT("从当前控件树创建新文件。目标包名用于后续生成，请填写尚未使用的包名。")))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
				[
					Field(TEXT("UIBlueprintLayouts/"), File)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
				[
					Field(TEXT("目标包名"), Package)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
				[
					SNew(STextBlock).Text(FText::FromString(bCustom ? TEXT("已采用 Designer 自定义尺寸。") : TEXT("请输入设计尺寸（1 到 16384）。")))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
				[
					Field(TEXT("设计宽度"), Width)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
				[
					Field(TEXT("设计高度"), Height)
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
						SNew(SButton).Text(FText::FromString(TEXT("取消"))).OnClicked_Lambda(Close)
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).Text(FText::FromString(TEXT("导出"))).OnClicked_Lambda(Export)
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
			Section.AddMenuEntry(TEXT("AutoBlueprintExportLayout"), FText::FromString(TEXT("导出布局 JSON…")),
				FText::FromString(TEXT("将未关联的 Widget Blueprint 导出为新的布局文件。")), FSlateIcon(),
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
