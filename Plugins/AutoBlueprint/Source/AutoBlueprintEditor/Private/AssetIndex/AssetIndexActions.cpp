#include "AssetIndex/AssetIndexActions.h"

#include "AssetIndex/AutoBlueprintIndexSettings.h"
#include "AssetIndex/ResourceIndex.h"
#include "AssetIndex/IndexTypes.h"
#include "AssetIndex/TextureIndex.h"
#include "AssetIndex/WidgetIndex.h"
#include "AutoBlueprintEditorContext.h"
#include "AutoBlueprintLog.h"
#include "AutoBlueprintText.h"
#include "Dom/JsonObject.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/App.h"
#include "Misc/MessageDialog.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

namespace AutoBlueprint::AssetIndex
{
	void FRebuildPreview::Build(const FRecords& Previous, const FRecords& Found)
	{
		Updated = Previous;
		Added.Reset();
		Changed.Reset();

		for (const auto& Pair : Found)
		{
			FIndexRecord Item = Pair.Value;

			if (const FIndexRecord* Prior = Previous.Find(Pair.Key))
			{
				Item.MergeMissing(*Prior);

				const FString Changes = Item.ChangesFrom(*Prior);

				if (!Changes.IsEmpty())
				{
					Changed.Add(Pair.Key + Changes);
				}
			}
			else
			{
				Added.Add(Pair.Key);
			}

			Updated.Add(Pair.Key, MoveTemp(Item));
		}

		Added.Sort();
		Changed.Sort();
	}

	struct FReview
	{
		bool bClean = false;
		bool bUpgrade = false;
		TArray<FString> TypeChanges;
		FTableWrites Tables;
		TArray<FString> MissingPreviews;
		TArray<FString> Missing;
		TArray<FString> Outside;
		TArray<FString> Unreadable;
		FRebuildPreview Preview;
		struct FDecision
		{
			TSet<FString> Selected;
			bool bConfirmed = false;
		};

		const TSharedRef<FDecision> Decision = MakeShared<FDecision>();

		void AddRows(const TSharedRef<SScrollBox>& Rows, const FText& Label, const TArray<FString>& Paths, bool bSelectable)
		{
			if (Paths.IsEmpty())
			{
				return;
			}

			Rows->AddSlot().Padding(4, 8)
			[
				SNew(STextBlock).Text(FText::Format(FText::FromString(TEXT("{0} ({1})")), Label, FText::AsNumber(Paths.Num())))
			];

			for (const FString& Path : Paths)
			{
				const auto Line = SNew(STextBlock).Text(FText::FromString(Path)).AutoWrapText(true);

				if (bSelectable)
				{
					Rows->AddSlot().Padding(12, 2)
					[
						SNew(SCheckBox).OnCheckStateChanged_Lambda([Choice = Decision, Path](ECheckBoxState State)
						{
							if (State == ECheckBoxState::Checked)
							{
								Choice->Selected.Add(Path);
							}
							else
							{
								Choice->Selected.Remove(Path);
							}
						})
						[
							Line
						]
					];
				}
				else
				{
					Rows->AddSlot().Padding(12, 2)[Line];
				}
			}
		}

		bool Confirm()
		{
			const auto Rows = SNew(SScrollBox);
			const auto Window = SNew(SWindow)
				.Title(bClean ? UiText(TEXT("Clean Asset Index"), TEXT("清理失效索引")) : UiText(TEXT("Rebuild Asset Index"), TEXT("重建资源索引")))
				.ClientSize(FVector2D(820, 590)).SupportsMinimize(false).SupportsMaximize(false);
			const TWeakPtr<SWindow> WeakWindow = Window;
			const FText Summary = FText::Format(UiText(
				TEXT("New {0}    Updated {1}    Missing {2}    Outside scope {3}    Unreadable {4}"),
				TEXT("新增 {0}    更新 {1}    本机缺失 {2}    范围外 {3}    无法读取 {4}")),
				FText::AsNumber(Preview.Added.Num()), FText::AsNumber(Preview.Changed.Num()),
				FText::AsNumber(Missing.Num()), FText::AsNumber(Outside.Num()), FText::AsNumber(Unreadable.Num()));

			if (bUpgrade)
			{
				Rows->AddSlot().Padding(4, 8)
				[
					SNew(STextBlock).Text(UiText(TEXT("Confirm to rebuild this v1/v2 index as v3."),
						TEXT("确认后将旧版索引重建为 v3。")))
				];
			}

			AddRows(Rows, bClean ? UiText(TEXT("Unused types"), TEXT("未引用的类型")) : UiText(TEXT("New or changed types"), TEXT("新增或变化的类型")), TypeChanges, false);
			AddRows(Rows, UiText(TEXT("New"), TEXT("新增")), Preview.Added, false);
			AddRows(Rows, UiText(TEXT("Updated"), TEXT("更新")), Preview.Changed, false);
			AddRows(Rows, UiText(TEXT("String table files to create or update"), TEXT("新增或更新的字符串表明细")), Tables.Changes, false);
			AddRows(Rows, UiText(TEXT("Missing previews"), TEXT("待补齐预览")), MissingPreviews, false);
			AddRows(Rows, UiText(TEXT("Missing locally"), TEXT("本机缺失")), Missing, bClean);
			AddRows(Rows, UiText(TEXT("Outside scope"), TEXT("范围外")), Outside, bClean);
			AddRows(Rows, UiText(TEXT("Unreadable"), TEXT("无法读取")), Unreadable, false);

			Window->SetContent(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(12)
				[
					SNew(STextBlock).Text(FText::FromString(IndexFilename())).AutoWrapText(true)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(12, 4)
				[
					SNew(STextBlock).Text(Summary)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(12, 4)
				[
					SNew(STextBlock).AutoWrapText(true).Text(bClean
						? UiText(TEXT("Sync Git and LFS first. Remove only checked entries from the shared index. Assets are kept."),
							TEXT("请先同步 Git 和 LFS。仅从共享索引移除勾选项，保留实际资产。"))
						: UiText(TEXT("Add and update saved textures, widgets, materials and string tables. Fill missing previews. Keep all other records."),
							TEXT("新增或更新已保存的贴图、控件蓝图、材质及字符串表，补齐缺失预览，保留其余记录。")))
				]
				+ SVerticalBox::Slot().FillHeight(1).Padding(12)
				[
					Rows
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(12)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(8, 0)
					[
						SNew(SButton).Text(UiText(TEXT("Cancel"), TEXT("取消"))).OnClicked_Lambda([WeakWindow]
						{
							WeakWindow.Pin()->RequestDestroyWindow();
							return FReply::Handled();
						})
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).Text(bClean ? UiText(TEXT("Remove selected"), TEXT("确认移除所选记录"))
							: UiText(TEXT("Confirm rebuild"), TEXT("确认重建")))
						.IsEnabled_Lambda([Choice = Decision, bRemove = bClean && TypeChanges.IsEmpty()]
						{
							return !bRemove || !Choice->Selected.IsEmpty();
						})
						.OnClicked_Lambda([Choice = Decision, WeakWindow]
						{
							Choice->bConfirmed = true;
							WeakWindow.Pin()->RequestDestroyWindow();
							return FReply::Handled();
						})
					]
				]);

			FSlateApplication::Get().AddModalWindow(Window, FSlateApplication::Get().GetActiveTopLevelWindow());
			return Decision->bConfirmed;
		}
	};

	bool PlanIndexCleanup(const FSnapshot& Original, const TSet<FString>& Selected,
		TFunctionRef<bool(const FString&)> CanRemove, FRecords& Kept, TArray<FString>& Removed, FString& Error)
	{
		Kept = Original.Records;
		Removed.Reset();

		for (const FString& Path : Selected)
		{
			if (!CanRemove(Path))
			{
				return false;
			}

			Kept.Remove(Path);
		}

		FIndexTypes Retained;

		if (!GatherIndexTypes(Kept, Retained, Error))
		{
			return false;
		}

		for (const auto& Pair : Original.Types)
		{
			if (!Retained.Contains(Pair.Key))
			{
				Removed.Add(Pair.Key);
			}
		}

		Removed.Sort();
		return true;
	}

	static void Notify(const FString& Message)
	{
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Message));
	}

	static void ReviewIndex(bool bClean)
	{
		FString Code;
		FString Error;
		const FString File = IndexFilename();

		if (!CheckEditorContext(Code, Error) || FApp::IsUnattended() || GIsRunningUnattendedScript || !FSlateApplication::IsInitialized())
		{
			UE_LOG(LogAutoBlueprint, Warning, TEXT("%s"), Ui(TEXT("Index confirmation requires an idle interactive editor."),
				TEXT("请在编辑器空闲时交互确认索引操作。")));
			return;
		}

		for (;;)
		{
			FScope Scope;
			FSnapshot Original;
			FReview Review;
			FRecords Found;

			Review.bClean = bClean;

			if (!ReadScope(Scope))
			{
				Notify(Ui(TEXT("Check index directories in Config/DefaultGame.ini."), TEXT("请检查 Config/DefaultGame.ini 中的索引目录。")));
				return;
			}

			if (!ReadIndex(File, Original, Error))
			{
				Notify(File + TEXT("\n") + Error);
				return;
			}

			Review.bUpgrade = !bClean && Original.bExists && Original.Version < 3;

			if (!WaitForRegistry() || (!bClean && (!ScanTextures(Scope, Found, Review.Unreadable)
				|| !ScanWidgets(Scope, Found, Review.Unreadable) || !ScanResources(Scope, Found, Review.Unreadable))))
			{
				Notify(Ui(TEXT("Asset Registry scan incomplete. Try again later."), TEXT("资产注册表未完成扫描，请稍后重试。")));
				return;
			}

			for (const auto& Pair : Original.Records)
			{
				if (!Scope.Contains(Pair.Key))
				{
					Review.Outside.Add(Pair.Key);
				}
				else if (!Found.Contains(Pair.Key))
				{
					if (IsStaleIndexEntry(Pair.Key))
					{
						Review.Unreadable.Remove(Pair.Key);
						Review.Missing.Add(Pair.Key);
					}
					else if (!bClean)
					{
						Review.Unreadable.AddUnique(Pair.Key);
					}
				}
			}

			Review.Missing.Sort();
			Review.Outside.Sort();
			Review.Unreadable.Sort();

			if (!bClean)
			{
				if (!Review.Tables.Prepare(File, Found, Error))
				{
					Notify(Error);
					return;
				}

				Review.Preview.Build(Original.Records, Found);

				for (const auto& Pair : Found)
				{
					if (Pair.Value.bReusable && !Pair.Value.Properties->HasField(TEXT("preview_file")))
					{
						Review.MissingPreviews.Add(Pair.Key);
					}
				}

				Review.MissingPreviews.Sort();
			}

			if (Review.bUpgrade && (!Review.Unreadable.IsEmpty() || !Review.Outside.IsEmpty() || !Review.Missing.IsEmpty()))
			{
				Notify(FString(Ui(TEXT("Incomplete migration. Resolve unreadable, missing or excluded entries before rebuilding. "),
					TEXT("无法完整升级，请先处理无法读取、缺失或范围外的记录。"))) +
					FString::Join(Review.Unreadable, TEXT("\n")) + TEXT("\n") + FString::Join(Review.Missing, TEXT("\n"))
					+ TEXT("\n") + FString::Join(Review.Outside, TEXT("\n")));
				return;
			}

			FIndexTypes Proposed;

			if (!GatherIndexTypes(bClean ? Original.Records : Review.Preview.Updated, Proposed, Error))
			{
				Notify(Error);
				return;
			}

			for (const auto& Pair : bClean ? Original.Types : Proposed)
			{
				const auto* Prior = (bClean ? Proposed : Original.Types).Find(Pair.Key);

				if (!Prior || !FJsonValue::CompareEqual(**Prior, *Pair.Value))
				{
					Review.TypeChanges.Add(Pair.Key);
				}
			}

			Review.TypeChanges.Sort();

			if (bClean && Review.TypeChanges.IsEmpty() && Review.Outside.IsEmpty() && Review.Missing.IsEmpty())
			{
				Notify(Ui(TEXT("No missing or out-of-scope entries."), TEXT("没有本机缺失或范围外的索引记录。")));
				return;
			}

			if (!Review.Confirm())
			{
				return;
			}

			if (!Scope.IsCurrent() || !Original.Matches(File) || !Review.Tables.Matches(File))
			{
				Notify(Ui(TEXT("Inputs changed. Review the refreshed preview."), TEXT("设置或索引已变化，请重新核对预览。")));
				continue;
			}

			if (bClean)
			{
				if (!WaitForRegistry())
				{
					Notify(Ui(TEXT("Asset scan incomplete. Index unchanged."), TEXT("资产扫描尚未完成，索引未修改。")));
					return;
				}

				auto CanRemove = [&Scope](const FString& Path)
				{
					return !Scope.Contains(Path) || IsStaleIndexEntry(Path);
				};

				TArray<FString> Removed;

				if (!PlanIndexCleanup(Original, Review.Decision->Selected, CanRemove, Review.Preview.Updated, Removed, Error))
				{
					Notify(Ui(TEXT("Assets changed. Review again."), TEXT("资产状态已变化，请重新核对预览。")));
					continue;
				}

				if (!Removed.IsEmpty())
				{
					const FString Message = FString(Ui(TEXT("Remove these unused index types?\n"), TEXT("移除以下不再使用的索引类型？\n")))
						+ FString::Join(Removed, TEXT("\n"));

					if (FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(Message)) != EAppReturnType::Yes)
					{
						return;
					}
				}

				// Git/LFS may restore a package while the second dialog is open.
				TArray<FString> FinalRemoved;

				if (!WaitForRegistry() || !Scope.IsCurrent() || !Original.Matches(File)
					|| !Review.Tables.Matches(File)
					|| !PlanIndexCleanup(Original, Review.Decision->Selected, CanRemove, Review.Preview.Updated, FinalRemoved, Error)
					|| Removed != FinalRemoved)
				{
					Notify(Ui(TEXT("Cleanup inputs changed. Review again."), TEXT("清理条件已变化，请重新核对预览。")));
					continue;
				}
			}

			if (!bClean && !Review.MissingPreviews.IsEmpty())
			{
				// Render only newly scanned entries after confirmation. Never load a missing teammate's asset.
				FillMissingPreviews(Review.MissingPreviews, Review.Preview.Updated);

				if (!Scope.IsCurrent() || !Original.Matches(File) || !Review.Tables.Matches(File))
				{
					Notify(Ui(TEXT("Inputs changed. Review again."), TEXT("设置或索引已变化，请重新核对。")));
					continue;
				}
			}

			if (!Scope.IsCurrent())
			{
				continue;
			}

			const EWriteResult Result = WriteIndex(File, Original, Review.Preview.Updated, Error, Review.Tables, !bClean, bClean);

			if (Result == EWriteResult::Changed)
			{
				Notify(Ui(TEXT("Index changed. Review the refreshed preview."), TEXT("索引已变化，请重新核对预览。")));
				continue;
			}

			if (Result == EWriteResult::Failed)
			{
				Notify(File + TEXT("\n") + Error);
			}
			else
			{
				UE_LOG(LogAutoBlueprint, Log, TEXT("%s %s"), Ui(TEXT("Index operation complete."), TEXT("索引操作完成。")), *File);
			}

			return;
		}
	}

	void Rebuild()
	{
		ReviewIndex(false);
	}

	void Clean()
	{
		ReviewIndex(true);
	}
}
