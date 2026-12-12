#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class UWidget;

namespace AutoBlueprint::LayoutTemplate
{
	struct FTextureReferences
	{
		TMap<FString, FString> Aliases;
		TSharedRef<FJsonObject> Resources;

		FTextureReferences();
	};

	bool WriteWidgetPropertiesToJson(FJsonObject& Node, FJsonObject& Props, UWidget& Widget,
		FTextureReferences& Textures, FString& Error);
}
