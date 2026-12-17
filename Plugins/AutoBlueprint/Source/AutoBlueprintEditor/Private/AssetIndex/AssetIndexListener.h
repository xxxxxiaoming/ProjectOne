#pragma once

#include "AssetIndex/AssetIndexStore.h"
#include "Containers/Ticker.h"
#include "UObject/ObjectSaveContext.h"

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
		void Flush();

		TSet<TWeakObjectPtr<UBlueprint>> Watching;
		TSet<TWeakObjectPtr<UBlueprint>> Recompiled;
		TMap<FString, TWeakObjectPtr<UWidgetBlueprint>> PreviewRequests;
		FRecords Pending;
		FTSTicker::FDelegateHandle TickHandle;
	};
}
