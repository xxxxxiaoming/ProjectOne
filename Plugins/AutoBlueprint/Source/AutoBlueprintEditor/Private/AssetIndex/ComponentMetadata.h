#pragma once

#include "CoreMinimal.h"

class UWidgetBlueprint;
class FJsonObject;

namespace AutoBlueprint
{
	struct FLayoutSpec;
}

namespace AutoBlueprint::AssetIndex
{
	struct FComponentMetadata
	{
		bool bReusable = false;
		FString Description;
		TArray<FString> Tags;
	};

	bool ReadComponentMetadata(UWidgetBlueprint& Blueprint, FComponentMetadata& Info);
	void SetReusable(UWidgetBlueprint& Blueprint, bool bReusable);
	void SetDescription(UWidgetBlueprint& Blueprint, const FString& Description, const TArray<FString>& Tags);
	void ApplyLayoutMetadata(UWidgetBlueprint& Blueprint, const FLayoutSpec& Layout);
	bool ExportComponentMetadata(UWidgetBlueprint& Blueprint, FJsonObject& Asset, FString& Error);
}
