#pragma once

#include "CoreMinimal.h"

class UWidgetBlueprint;

namespace AutoBlueprint
{
	void BindLayoutSource(UWidgetBlueprint& Blueprint, const FString& Relative);
	FString GetBoundLayoutSource(UWidgetBlueprint& Blueprint);

	/** Builds and validates a complete tree and resource list for the existing layout. */
	bool PrepareLayoutWriteback(UWidgetBlueprint& Blueprint, const FString& Relative, FString& Candidate, FString& Error);
	bool OverwriteBoundLayout(UWidgetBlueprint& Blueprint, const FString& Relative, FString& Error);
}
