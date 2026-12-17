#pragma once

#include "CoreMinimal.h"

struct FAssetData;
struct FToolMenuSection;

namespace AutoBlueprint::AssetIndex
{
	void AddComponentActions(FToolMenuSection& Section, const FAssetData& Asset);
	bool OfferRebuild();
}
