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
#include "Misc/CoreDelegates.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Package.h"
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
		FCoreDelegates::OnPostEngineInit.RemoveAll(this);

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

		Watching.Reset();
		Recompiled.Reset();
		PreviewRequests.Reset();
		UPackage::PackageSavedWithContextEvent.RemoveAll(this);
		FTSTicker::RemoveTicker(TickHandle);
		TickHandle.Reset();
		Flush();
	}

	void FAssetIndexListener::AfterSave(const FString& Filename, UPackage* Package, FObjectPostSaveContext Context)
	{
		if (!IsInGameThread() || !Package || !Context.SaveSucceeded() || !Context.IsUpdatingLoadedPath()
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

			if (!DescribeWidget(*Blueprint, Item))
			{
				Pending.Remove(Path);
				PreviewRequests.Remove(Path);
				UE_LOG(LogAutoBlueprint, Warning, TEXT("%s %s"), *Path, Ui(TEXT("Cannot index saved component."), TEXT("无法登记已保存的组件。")));
				return;
			}

			if (Item.bReusable && (bCompiled || PreviewRequests.Contains(Path)))
			{
				PreviewRequests.Add(Path, Blueprint);
			}
			else
			{
				PreviewRequests.Remove(Path);
			}

			Pending.Add(Path, MoveTemp(Item));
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
		if (GIsSavingPackage || IsGarbageCollecting())
		{
			// keep this callback, call it next tick.
			return true;
		}

		TickHandle.Reset();
		Flush();

		// delete this callback.
		return false;
	}

	void FAssetIndexListener::Flush()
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

		FSnapshot Original;

		if (!IsEngineExitRequested() && bHasComponents
			&& ReadIndex(IndexFilename(), Original, Error))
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

		if (!MergeSaved(IndexFilename(), Batch, Error))
		{
			UE_LOG(LogAutoBlueprint, Warning, TEXT("%s %s %s"), Ui(TEXT("Assets saved. Index update failed."),
				TEXT("资产已保存，索引更新失败。")), *IndexFilename(), *Error);
		}
	}
}
