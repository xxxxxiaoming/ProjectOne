#pragma once

#include "AssetIndex/AssetIndexStore.h"

class UWidgetBlueprint;

namespace AutoBlueprint::AssetIndex
{
	struct FScope;

	FString PreviewPath(const FString& ObjectPath);
	bool ValidWidgetProperties(const FString& ObjectPath, const FIndexRecord& Record, bool bV3 = true);
	bool DescribeWidget(UWidgetBlueprint& Blueprint, FIndexRecord& Record);
	bool ScanWidgets(const FScope& Scope, FRecords& Found, TArray<FString>& Unreadable);

	// Render the saved Designer state without updating the shared index.
	bool RenderPreviewFile(UWidgetBlueprint& Blueprint, const FString& File);
	bool RefreshPreview(UWidgetBlueprint& Blueprint, FIndexRecord& Record);
	void FillMissingPreviews(const TArray<FString>& Paths, FRecords& Updated);
}
