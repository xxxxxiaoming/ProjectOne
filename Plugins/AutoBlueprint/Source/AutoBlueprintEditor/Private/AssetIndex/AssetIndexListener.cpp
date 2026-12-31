#include "AssetIndex/AssetIndexListener.h"

#include "AssetIndex/AutoBlueprintIndexSettings.h"
#include "AssetIndex/ResourceIndex.h"
#include "Assets/ResourceType.h"
#include "AssetIndex/TextureIndex.h"
#include "AssetIndex/WidgetIndex.h"
#include "AutoBlueprintLog.h"
#include "AutoBlueprintText.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Engine/Texture2D.h"
#include "Engine/UserDefinedStruct.h"
#include "Misc/CoreDelegates.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Package.h"
#include "UObject/UObjectBase.h"
#include "WidgetBlueprint.h"

namespace AutoBlueprint::AssetIndex
{
	void FAssetIndexListener::WatchCompilation()
	{
		if (GEditor)
		{
			GEditor->OnBlueprintPreCompile().AddRaw(this, &FAssetIndexListener::BeforeCompile);
		}
	}

	void FAssetIndexListener::BeforeCompile(UBlueprint* Blueprint)
	{
		if (Blueprint && Blueprint->IsA<UWidgetBlueprint>())
		{
			Recompiled.Remove(Blueprint);

			if (!Watching.Contains(Blueprint))
			{
				Watching.Add(Blueprint);
				Blueprint->OnCompiled().AddRaw(this, &FAssetIndexListener::Compiled);
			}
		}
	}

	void FAssetIndexListener::Compiled(UBlueprint* Blueprint)
	{
		if (Blueprint && (Blueprint->Status == BS_UpToDate || Blueprint->Status == BS_UpToDateWithWarnings))
		{
			Recompiled.Add(Blueprint);
		}
	}

	void FAssetIndexListener::Start()
	{
		if (bListening)
		{
			return;
		}

		bListening = true;
		FCoreDelegates::OnEnginePreExit.AddRaw(this, &FAssetIndexListener::OnEnginePreExit);

		if (GEditor)
		{
			WatchCompilation();
		}
		else
		{
			FCoreDelegates::OnPostEngineInit.AddRaw(this, &FAssetIndexListener::WatchCompilation);
		}

		UPackage::PackageSavedWithContextEvent.AddRaw(this, &FAssetIndexListener::AfterSave);
	}

	void FAssetIndexListener::Stop()
	{
		// ShutdownModule can run after UObject teardown. Never read settings here.
		Finish(false);
	}

	void FAssetIndexListener::OnEnginePreExit()
	{
		Finish(true);
	}

	void FAssetIndexListener::Finish(bool bDrainPending)
	{
		if (!bListening)
		{
			return;
		}

		bListening = false;
		FCoreDelegates::OnEnginePreExit.RemoveAll(this);
		FCoreDelegates::OnPostEngineInit.RemoveAll(this);
		UPackage::PackageSavedWithContextEvent.RemoveAll(this);
		FTSTicker::RemoveTicker(TickHandle);
		TickHandle.Reset();

		const bool bObjectsAvailable = UObjectInitialized() && !GExitPurge;

		if (bObjectsAvailable)
		{
			if (GEditor)
			{
				GEditor->OnBlueprintPreCompile().RemoveAll(this);
			}

			for (const auto& Weak : Watching)
			{
				if (UBlueprint* Blueprint = Weak.Get())
				{
					Blueprint->OnCompiled().RemoveAll(this);
				}
			}
		}

		if (!RetryWidgets.IsEmpty())
		{
			UE_LOG(LogAutoBlueprint, Warning, TEXT("%s"), Ui(
				TEXT("Some saved widgets could not be indexed before shutdown. Rebuild the index."),
				TEXT("退出前部分已保存组件未能登记，请重建资产索引。")));
		}

		RetryWidgets.Reset();
		Watching.Reset();
		Recompiled.Reset();
		PreviewRequests.Reset();

		if (Pending.IsEmpty())
		{
			return;
		}

		if (bDrainPending && bObjectsAvailable && IsInGameThread() && !GIsSavingPackage && !IsGarbageCollecting())
		{
			UE_LOG(LogAutoBlueprint, Log, TEXT("AssetIndex OnEnginePreExit: pending=%d"), Pending.Num());
			Flush(false);
			return;
		}

		UE_LOG(LogAutoBlueprint, Warning, TEXT("AssetIndex: skipped %d pending updates during shutdown. Rebuild the index. / 退出时跳过 %d 条更新，请重建索引。"),
			Pending.Num(), Pending.Num());
		Pending.Reset();
	}

	void FAssetIndexListener::AfterSave(const FString& Filename, UPackage* Package, FObjectPostSaveContext Context)
	{
		if (!IsInGameThread() || !bListening || !Package || !Context.SaveSucceeded() || !Context.IsUpdatingLoadedPath()
			|| Context.IsCooking() || Context.IsProceduralSave() || (Context.GetSaveFlags() & (SAVE_FromAutosave | SAVE_KeepDirty))
			|| !Package->GetName().StartsWith(TEXT("/Game/")))
		{
			return;
		}

		UObject* Asset = Package->FindAssetInPackage();

		if (!Asset || !Asset->IsAsset())
		{
			return;
		}

		const FString Path = Asset->GetPathName();

		// Copy values now. A later tick may see a different, unsaved editor state.
		if (Asset->GetClass() == UTexture2D::StaticClass())
		{
			Pending.Add(Path, DescribeTexture(*CastChecked<UTexture2D>(Asset)));
		}
		else if (UWidgetBlueprint* Blueprint = Cast<UWidgetBlueprint>(Asset))
		{
			FIndexRecord Item;
			const bool bCompiled = Recompiled.Remove(Blueprint) > 0;

			RetryWidgets.Remove(Path);

			if (!DescribeWidget(*Blueprint, Item))
			{
				Pending.Remove(Path);
				RetryWidgets.Add(Path, Blueprint);
			}
			else
			{
				Pending.Add(Path, Item);
			}

			if ((Item.bReusable || RetryWidgets.Contains(Path)) && (bCompiled || PreviewRequests.Contains(Path)))
			{
				PreviewRequests.Add(Path, Blueprint);
			}
			else
			{
				PreviewRequests.Remove(Path);
			}
		}
		else if (Asset->IsA<UUserDefinedStruct>())
		{
			UE_LOG(LogAutoBlueprint, Warning, TEXT("%s %s"), *Path,
				Ui(TEXT("Structure saved. Rebuild the asset index to refresh its users."), TEXT("结构体已保存，请重建索引以更新使用它的组件。")));
			return;
		}
		else if (!ResourceType(*Asset).IsEmpty() && !Asset->IsA<UTexture2D>())
		{
			FIndexRecord Item;

			if (!DescribeResource(*Asset, Item))
			{
				Pending.Remove(Path);
				UE_LOG(LogAutoBlueprint, Warning, TEXT("%s %s"), *Path,
					Ui(TEXT("Cannot index saved resource."), TEXT("无法登记已保存的资源。")));
				return;
			}

			Pending.Add(Path, MoveTemp(Item));
		}
		else
		{
			return;
		}

		if (!TickHandle.IsValid())
		{
			TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FAssetIndexListener::Tick));
		}
	}

	bool FAssetIndexListener::Tick(float)
	{
		if (!bListening || IsEngineExitRequested())
		{
			TickHandle.Reset();
			return false;
		}

		if (GIsSavingPackage || IsGarbageCollecting())
		{
			// keep this callback, call it next tick.
			return true;
		}

		TickHandle.Reset();

		// A dependent structure may have been saved after the widget in the same Save All.
		const auto Retry = MoveTemp(RetryWidgets);

		for (const auto& Pair : Retry)
		{
			UWidgetBlueprint* Blueprint = Pair.Value.Get();
			FIndexRecord Item;

			if (Blueprint && Blueprint->GetPathName() == Pair.Key && !Blueprint->GetOutermost()->IsDirty()
				&& DescribeWidget(*Blueprint, Item))
			{
				Pending.Add(Pair.Key, MoveTemp(Item));
			}
			else
			{
				PreviewRequests.Remove(Pair.Key);
				UE_LOG(LogAutoBlueprint, Warning, TEXT("%s %s"), *Pair.Key,
					Ui(TEXT("Save dependencies and rebuild the index."), TEXT("请保存依赖并重建索引。")));
			}
		}

		Flush(true);

		// delete this callback.
		return false;
	}

	void FAssetIndexListener::Flush(bool bAllowPreview)
	{
		if (Pending.IsEmpty())
		{
			return;
		}

		FScope Scope;
		FRecords Batch = MoveTemp(Pending);
		const auto Requests = MoveTemp(PreviewRequests);
		FString Error;

		if (!ReadScope(Scope))
		{
			UE_LOG(LogAutoBlueprint, Warning, TEXT("%s"), Ui(TEXT("Assets saved. Invalid index settings in Config/DefaultGame.ini."),
				TEXT("资产已保存。Config/DefaultGame.ini 中的索引设置无效。")));
			return;
		}

		bool bHasComponents = false;

		for (auto It = Batch.CreateIterator(); It; ++It)
		{
			if (!Scope.Contains(It.Key()))
			{
				It.RemoveCurrent();
			}
			else
			{
				bHasComponents |= It.Value().bReusable;
			}
		}

		if (Batch.IsEmpty())
		{
			return;
		}

#if WITH_DEV_AUTOMATION_TESTS
		const FString File = TestIndexFile.IsEmpty() ? IndexFilename() : TestIndexFile;
#else
		const FString File = IndexFilename();
#endif
		FSnapshot Original;

		if (bAllowPreview && !IsEngineExitRequested() && bHasComponents
			&& ReadIndex(File, Original, Error))
		{
			for (auto& Pair : Batch)
			{
				const FIndexRecord* Before = Original.Records.Find(Pair.Key);

				if (!Pair.Value.bReusable || (Before && Before->bReusable && !Requests.Contains(Pair.Key)))
				{
					continue;
				}

				UWidgetBlueprint* Blueprint = FindObject<UWidgetBlueprint>(nullptr, *Pair.Key);

				if (Blueprint && !Blueprint->GetOutermost()->IsDirty()
					&& (!Requests.Contains(Pair.Key) || Requests.FindChecked(Pair.Key).Get() == Blueprint))
				{
					RefreshPreview(*Blueprint, Pair.Value);
				}
			}
		}

		if (!MergeSaved(File, Batch, Error))
		{
			UE_LOG(LogAutoBlueprint, Warning, TEXT("%s %s %s"), Ui(TEXT("Assets saved. Index update failed."),
				TEXT("资产已保存，索引更新失败。")), *File, *Error);
		}
	}
}
