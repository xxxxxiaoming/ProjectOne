#pragma once

#include "CoreMinimal.h"

class FProperty;

namespace AutoBlueprint::InstanceProperties
{
	enum class EKind : uint8
	{
		Unsupported, Boolean, Int32, Int64, Float, Double, String, Name, Enum,
		Vector2D, Margin, Color, LinearColor, Asset, Brush, Text
	};

	EKind KindOf(const FProperty& Field);
	const UEnum* EnumOf(const FProperty& Field);
	bool Selectable(const UEnum& Enum, int32 Index);
	bool AcceptsAsset(const FProperty& Field, const FString& Type);
}
