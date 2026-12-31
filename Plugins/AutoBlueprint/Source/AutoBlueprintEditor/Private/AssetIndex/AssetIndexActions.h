#pragma once

#include "AssetIndex/AssetIndexStore.h"

namespace AutoBlueprint::AssetIndex
{
	struct FRebuildPreview
	{
		FRecords Updated;
		TArray<FString> Added;
		TArray<FString> Changed;

		void Build(const FRecords& Previous, const FRecords& Found);
	};

	bool PlanIndexCleanup(const FSnapshot& Original, const TSet<FString>& Selected,
		TFunctionRef<bool(const FString&)> CanRemove, FRecords& Kept, TArray<FString>& Removed, FString& Error);
	void Rebuild();
	void Clean();
}
