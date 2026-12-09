#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class UWidget;

namespace AutoBlueprint
{
	struct FWidgetTypeDescriptor;

	namespace LayoutTemplate
	{
		bool Project(FJsonObject& Node, UWidget* Widget, const FWidgetTypeDescriptor* Parent, FString& Error);
	}
}
