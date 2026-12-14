#pragma once

#include "CoreMinimal.h"

class UWidgetBlueprint;
class UWidgetTree;
struct FAutoBlueprintDiagnostic;

namespace AutoBlueprint
{
	class FResolvedResources;
	struct FLayoutSpec;

	/** Read-only capability gate after protocol validation, before any package creation. */
	bool ValidateLayoutBuildCapabilities(const FLayoutSpec& Layout, TArray<FAutoBlueprintDiagnostic>& Diagnostics);

	/** Also used to check export fidelity on a transient tree. */
	bool PopulateLayoutTree(UWidgetTree& Tree, const FLayoutSpec& Layout, const FResolvedResources& Resources,
		TArray<FAutoBlueprintDiagnostic>& Diagnostics);

	/** Construct asset templates in the Blueprint-owned tree from a fully validated layout. */
	bool BuildLayoutWidgetTree(UWidgetBlueprint& Blueprint, const FLayoutSpec& Layout, const FResolvedResources& Resources,
		TArray<FAutoBlueprintDiagnostic>& Diagnostics);
}
