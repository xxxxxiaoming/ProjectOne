#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "UObject/ObjectSaveContext.h"

class UWidgetBlueprint;

namespace AutoBlueprint
{
	class FLayoutSaveListener
	{
	public:
		void Start();
		void Stop();
		void BindExisting(const TArray<FString>& Args);

	private:
		void BeforeSave(UObject* Object, FObjectPreSaveContext Context);
		void AfterSave(const FString& Filename, UPackage* Package, FObjectPostSaveContext Context);
		bool PromptAfterSave(float DeltaTime);

		struct FPendingSave
		{
			TWeakObjectPtr<UWidgetBlueprint> Blueprint;
			FString Relative;
		};

		TMap<TWeakObjectPtr<UPackage>, FPendingSave> Saving;
		TArray<FPendingSave> Saved;
		FTSTicker::FDelegateHandle TickHandle;
	};
}
