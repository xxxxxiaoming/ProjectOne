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

	void Rebuild();
	void Clean();
}
