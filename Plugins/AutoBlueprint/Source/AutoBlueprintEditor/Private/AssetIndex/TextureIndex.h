#pragma once

#include "AssetIndex/AssetIndexStore.h"

class UTexture2D;

namespace AutoBlueprint::AssetIndex
{
	struct FScope;

	FIndexRecord DescribeTexture(const UTexture2D& Texture);
	bool WaitForRegistry();
	bool ScanTextures(const FScope& Scope, FRecords& Found, TArray<FString>& Unreadable);
	bool IsStaleIndexEntry(const FString& ObjectPath);
}
