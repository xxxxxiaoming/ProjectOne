#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class UWidget;

namespace AutoBlueprint::LayoutTemplate
{
	struct FResourceReferences
	{
		TMap<FString, FString> Aliases;
		TSharedRef<FJsonObject> Resources;

		FResourceReferences();
		FString Reference(const FString& Path, const FString& Type);
	};

	bool WriteWidgetPropertiesToJson(FJsonObject& Node, FJsonObject& Props, UWidget& Widget,
		FResourceReferences& References, FString& Error);
}
