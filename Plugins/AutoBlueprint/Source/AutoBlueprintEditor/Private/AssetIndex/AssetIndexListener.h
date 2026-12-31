#pragma once

#include "AssetIndex/AssetIndexStore.h"
#include "Containers/Ticker.h"
#include "UObject/ObjectSaveContext.h"

class FAutoBlueprintIndexShutdownTest;
class UBlueprint;
class UWidgetBlueprint;

namespace AutoBlueprint::AssetIndex
{
	class FAssetIndexListener
	{
	public:
		void Start();
		void Stop();

	private:
		void WatchCompilation();
		void BeforeCompile(UBlueprint* Blueprint);
		void Compiled(UBlueprint* Blueprint);
		void AfterSave(const FString& Filename, UPackage* Package, FObjectPostSaveContext Context);
		bool Tick(float DeltaTime);
		void OnEnginePreExit();
		void Finish(bool bDrainPending);
		void Flush(bool bAllowPreview);

		bool bListening = false;

#if WITH_DEV_AUTOMATION_TESTS
		friend class ::FAutoBlueprintIndexShutdownTest;
		FString TestIndexFile;
#endif

		TSet<TWeakObjectPtr<UBlueprint>> Watching;
		TSet<TWeakObjectPtr<UBlueprint>> Recompiled;
		TMap<FString, TWeakObjectPtr<UWidgetBlueprint>> PreviewRequests;
		// Retry only on an ordinary tick after Save All. Never load or inspect assets during shutdown.
		TMap<FString, TWeakObjectPtr<UWidgetBlueprint>> RetryWidgets;
		FRecords Pending;
		FTSTicker::FDelegateHandle TickHandle;
	};
}
