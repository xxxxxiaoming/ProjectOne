#pragma once

class UWidget;

namespace AutoBlueprint
{
	struct FLayoutNode;

	// Configure serialized native template fields before Slate or its entry pool exists.
	bool ConfigureEntryWidgetTemplate(UWidget& Widget, const FLayoutNode& Node);
}
