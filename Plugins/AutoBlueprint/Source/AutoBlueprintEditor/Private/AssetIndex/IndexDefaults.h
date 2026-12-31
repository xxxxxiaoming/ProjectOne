#pragma once

#include "AssetIndex/AssetIndexStore.h"

namespace AutoBlueprint::AssetIndex
{
	bool ValidateIndexBrush(const TSharedPtr<FJsonValue>& Value, FString& Detail);
	bool IsIndexAssetType(const FString& Type);

	// Construct once per index. Do not reset the budget for each asset.
	struct FIndexDefaults
	{
		const FIndexTypes& Types;
		FString& Error;
		int32 Remaining = 100000;
		int32 BytesLeft = 16 * 1024 * 1024;

		bool Check(const FJsonObject& Field, const FString& Path);

	private:
		bool Visit(const FJsonObject& Field, const TSharedPtr<FJsonValue>& Value, const FString& Path, int32 Depth, FString& Identity);
		bool Fail(const FString& Path, const FString& Expected);
	};
}
