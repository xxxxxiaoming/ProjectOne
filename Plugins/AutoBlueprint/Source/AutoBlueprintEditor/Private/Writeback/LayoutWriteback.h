#pragma once

#include "CoreMinimal.h"

class UWidgetBlueprint;

namespace AutoBlueprint
{
	void BindLayoutSource(UWidgetBlueprint& Blueprint, const FString& Relative);
	FString GetBoundLayoutSource(UWidgetBlueprint& Blueprint);

	/** Reads the existing document and projects only supported template values into it. */
	bool PrepareLayoutWriteback(UWidgetBlueprint& Blueprint, const FString& Relative, FString& Candidate, FString& Error);
	bool OverwriteBoundLayout(UWidgetBlueprint& Blueprint, const FString& Relative, FString& Error);
}
