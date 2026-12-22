#pragma once

#include "Widgets/InstanceProperties/InstanceProperties.h"
#include "CoreMinimal.h"

class FJsonObject;
class UWidget;

namespace AutoBlueprint::LayoutTemplate
{
	bool ExportTree(FJsonObject& Document, UWidget* Root, FString& Error, FInstanceReport& Report);
}
