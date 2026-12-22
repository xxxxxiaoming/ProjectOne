#pragma once

#include "CoreMinimal.h"

namespace AutoBlueprint
{
	enum class EResourceUse : uint8
	{
		Texture,
		Material,
		MaterialInstance,
		Brush,
		StringTable
	};

	// Empty for unsupported resources. Names are also used in the shared index and reports.
	FString ResourceType(const UObject& Asset);
	FString MaterialDomainName(const UObject& Asset);
	bool MatchesResourceUse(const FString& Type, const FString& Domain, EResourceUse Use);
}
