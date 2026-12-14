#pragma once

#include "CoreMinimal.h"

class UWidgetBlueprintGeneratedClass;
struct FAutoBlueprintValidationResult;

namespace AutoBlueprint
{
	struct FLayoutSpec;
	struct FLayoutNode;

	// Resolve a canonical project class for a layout field. The caller retains it across asset work.
	UWidgetBlueprintGeneratedClass* ResolveWidgetClassReference(const FString& ClassPath, const FString& TargetPackage,
		const FLayoutNode& Node, const FString& JsonPath, FAutoBlueprintValidationResult& Result);

	// Resolve saved component classes and instance slots before any generation writes.
	void ValidateWidgetClassReferences(FLayoutSpec& Layout, FAutoBlueprintValidationResult& Result);
}
