#pragma once

#include "CoreMinimal.h"

class UWidget;

namespace AutoBlueprint
{
	struct FLayoutSpec;

	bool VerifyLayoutFidelity(UWidget& Source, const FLayoutSpec& Layout, FString& Error);
}
