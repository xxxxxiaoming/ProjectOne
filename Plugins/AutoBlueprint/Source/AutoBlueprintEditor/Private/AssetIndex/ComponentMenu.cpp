#include "AssetIndex/ComponentMenu.h"

#include "AssetIndex/AutoBlueprintIndexSettings.h"
#include "AssetIndex/ComponentMetadata.h"
#include "AssetIndex/WidgetIndex.h"
#include "AssetRegistry/AssetData.h"
#include "AutoBlueprintEditorContext.h"
#include "AutoBlueprintText.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/UIAction.h"
#include "Misc/App.h"
#include "Misc/MessageDialog.h"
#include "ToolMenus.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "WidgetBlueprint.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

namespace AutoBlueprint::AssetIndex
{
	static bool ShowDialog(const FText& Title, const TSharedRef<SWidget>& Content, const FText& Accept, const FText& Cancel)
	{
		FSlateApplication& Slate = FSlateApplication::Get();

		if (!Slate.CanAddModalWindow())
		{
			return false;
		}

		const auto Window = SNew(SWindow).Title(Title).SizingRule(ESizingRule::Autosized)
			.SupportsMaximize(false).SupportsMinimize(false);
		const TWeakPtr<SWindow> Weak = Window;
		const auto Accepted = MakeShared<bool>(false);

		Window->SetContent(
			SNew(SBox).WidthOverride(540).Padding(16)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					Content
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 12, 0, 0)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(6, 0)
					[
						SNew(SButton).Text(Cancel).OnClicked_Lambda([Weak]
						{
							Weak.Pin()->RequestDestroyWindow();
							return FReply::Handled();
						})
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).Text(Accept).OnClicked_Lambda([Weak, Accepted]
						{
							*Accepted = true;
							Weak.Pin()->RequestDestroyWindow();
							return FReply::Handled();
						})
					]
				]
			]);

		Slate.AddModalWindow(Window, Slate.GetActiveTopLevelWindow());
		return *Accepted;
	}

	bool OfferRebuild()
	{
		const auto Message = SNew(STextBlock).WrapTextAt(500).Text(UiText(
			TEXT("Directory settings saved. Newly included directories may contain assets missing from the index. Review a rebuild now?"),
			TEXT("目录设置已保存。收录范围已扩大，新增目录中可能有尚未登记的资源。是否立即重建资源索引？")));

		return ShowDialog(UiText(TEXT("Asset index scope expanded"), TEXT("索引范围已扩大")), Message,
			UiText(TEXT("Rebuild now"), TEXT("立即重建")), UiText(TEXT("Later"), TEXT("稍后处理")));
	}

	static void EditDetails(UWidgetBlueprint& Blueprint, const FComponentMetadata& Info)
	{
		const auto Description = SNew(SMultiLineEditableTextBox).Text(FText::FromString(Info.Description)).AutoWrapText(true);
		const auto Tags = SNew(SMultiLineEditableTextBox).Text(FText::FromString(FString::Join(Info.Tags, TEXT("\n"))));
		const auto Content = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
			[
				SNew(STextBlock).Text(UiText(TEXT("Description"), TEXT("组件描述")))
			]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(108)[Description]]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
			[
				SNew(STextBlock).Text(UiText(TEXT("Tags (one per line)"), TEXT("标签（每行一个）")))
			]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(100)[Tags]]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 6)
			[
				SNew(STextBlock).WrapTextAt(500).Text(UiText(
					TEXT("Leave a field empty to clear it. Save the Blueprint to update the index."),
					TEXT("留空可清除已有内容。应用后请保存蓝图以更新索引。")))
			];

		if (!ShowDialog(FText::FromString(Blueprint.GetName()), Content, UiText(TEXT("Apply"), TEXT("应用")), UiText(TEXT("Cancel"), TEXT("取消"))))
		{
			return;
		}

		const FString Text = Description->GetText().ToString();
		const FString Lines = Tags->GetText().ToString();
		const bool bTagsChanged = !Lines.Equals(FString::Join(Info.Tags, TEXT("\n")), ESearchCase::CaseSensitive);

		if (!bTagsChanged && Text.Equals(Info.Description, ESearchCase::CaseSensitive))
		{
			return;
		}

		TArray<FString> Values;

		if (!bTagsChanged)
		{
			Values = Info.Tags;
		}
		else
		{
			Lines.ParseIntoArrayLines(Values);
		}

		if (Text.Len() > 4096 || Values.Num() > 128 || Values.ContainsByPredicate([](const FString& Tag)
		{
			return Tag.Len() > 256;
		}))
		{
			FMessageDialog::Open(EAppMsgType::Ok, UiText(TEXT("Use up to 4096 characters and 128 tags of up to 256 characters each."),
				TEXT("描述最多 4096 字符，标签最多 128 个，每个最多 256 字符。")));
			return;
		}

		SetDescription(Blueprint, Text, Values);
	}

	enum class EComponentAction
	{
		Mark,
		Unmark,
		Edit,
		Preview
	};

	static void RunAction(FAssetData Asset, EComponentAction Action)
	{
		FString Code;
		FString Error;

		if (!CheckEditorContext(Code, Error) || FApp::IsUnattended() || !FSlateApplication::IsInitialized())
		{
			return;
		}

		TStrongObjectPtr<UWidgetBlueprint> Blueprint(Cast<UWidgetBlueprint>(Asset.GetAsset()));
		FComponentMetadata Info;

		if (!Blueprint.IsValid() || Blueprint->GetPathName() != Asset.GetObjectPathString() || !ReadComponentMetadata(*Blueprint.Get(), Info))
		{
			FMessageDialog::Open(EAppMsgType::Ok, UiText(TEXT("Cannot read this Widget Blueprint or its metadata."), TEXT("无法读取此控件蓝图或其元数据。")));
			return;
		}

		if (Action == EComponentAction::Edit)
		{
			EditDetails(*Blueprint.Get(), Info);
			return;
		}

		if (Action != EComponentAction::Preview)
		{
			const bool bMark = Action == EComponentAction::Mark;

			if (Info.bReusable != bMark)
			{
				SetReusable(*Blueprint.Get(), bMark);
			}

			return;
		}

		const FString Path = Blueprint->GetPathName();
		FIndexRecord Record;
		FScope Scope;
		FSnapshot Original;

		if (!Info.bReusable || Blueprint->GetOutermost()->IsDirty() || !ReadScope(Scope) || !Scope.Contains(Path)
			|| !DescribeWidget(*Blueprint.Get(), Record))
		{
			FMessageDialog::Open(EAppMsgType::Ok, UiText(TEXT("Mark and save a reusable component in an indexed directory first."),
				TEXT("请先在索引范围内标记并保存可复用组件。")));
			return;
		}

		if (!ReadIndex(IndexFilename(), Original, Error))
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(IndexFilename() + TEXT("\n") + Error));
			return;
		}

		if (!RefreshPreview(*Blueprint.Get(), Record))
		{
			FMessageDialog::Open(EAppMsgType::Ok, UiText(TEXT("Preview could not be refreshed. See Output Log."), TEXT("预览图未更新，请查看输出日志。")));
			return;
		}

		FRecords Saved;

		Saved.Add(Path, MoveTemp(Record));

		if (!Scope.IsCurrent() || !MergeSaved(IndexFilename(), Saved, Error))
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString(Ui(TEXT("Preview saved. Check index settings and rebuild.\n"),
				TEXT("预览图已保存，请检查配置并重建索引。\n"))) + Error));
		}
	}

	void AddComponentActions(FToolMenuSection& Section, const FAssetData& Asset)
	{
		auto Add = [&Section, &Asset](FName Id, const FText& Name, const FText& Hint, EComponentAction Action)
		{
			Section.AddMenuEntry(Id, Name, Hint, FSlateIcon(), FUIAction(FExecuteAction::CreateStatic(&RunAction, Asset, Action)));
		};

		Add(TEXT("AutoBlueprintMarkReusable"), UiText(TEXT("Mark as reusable"), TEXT("标记为可复用组件")),
			UiText(TEXT("Save the Blueprint to allow reuse by agents."), TEXT("保存蓝图后允许 Agent 复用此组件。")), EComponentAction::Mark);
		Add(TEXT("AutoBlueprintUnmarkReusable"), UiText(TEXT("Remove reusable flag"), TEXT("取消可复用标记")),
			UiText(TEXT("Keep the description and tags. Save to remove from reusable results."), TEXT("保留描述与标签，保存后退出复用候选。")), EComponentAction::Unmark);
		Add(TEXT("AutoBlueprintEditComponent"), UiText(TEXT("Edit component description…"), TEXT("编辑组件描述…")),
			UiText(TEXT("Edit description and tags in Blueprint metadata."), TEXT("编辑蓝图元数据中的描述和标签。")), EComponentAction::Edit);
		Add(TEXT("AutoBlueprintPreview"), UiText(TEXT("Regenerate preview"), TEXT("重新生成预览图")),
			UiText(TEXT("Render a saved reusable component to a transparent PNG."), TEXT("为已保存的可复用组件生成透明 PNG。")), EComponentAction::Preview);
	}
}
