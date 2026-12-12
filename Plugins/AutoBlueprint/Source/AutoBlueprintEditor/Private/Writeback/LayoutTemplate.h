#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class UWidget;

namespace AutoBlueprint::LayoutTemplate
{
	bool ExportTree(FJsonObject& Document, UWidget* Root, FString& Error);
}
