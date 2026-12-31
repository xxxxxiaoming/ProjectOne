#pragma once

#include "AssetIndex/AssetIndexStore.h"

class FProperty;

namespace AutoBlueprint::AssetIndex
{
	bool DescribeIndexField(const FProperty& Property, const void* Value, FJsonObject& Field, FIndexTypes& Types,
		const FString& AssetPath = FString());
	bool ValidateIndexTypes(FRecords& Records, const FIndexTypes& Types, FString& Error);
	bool GatherIndexTypes(const FRecords& Records, FIndexTypes& Types, FString& Error);
	TSharedPtr<FJsonObject> LegacyProperties(const TSharedPtr<FJsonObject>& Properties);
	bool ValidProperty(const TSharedPtr<FJsonValue>& Value);
}
