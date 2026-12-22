#pragma once

#include "AssetIndex/AssetIndexStore.h"

namespace AutoBlueprint::AssetIndex
{
	struct FScope;

	bool DescribeResource(const UObject& Asset, FIndexRecord& Out);
	bool ScanResources(const FScope& Scope, FRecords& Found, TArray<FString>& Unreadable);
	bool ValidResourceProperties(const FString& Path, const FIndexRecord& Item);
	FString TableFile(const FString& Path);
}
