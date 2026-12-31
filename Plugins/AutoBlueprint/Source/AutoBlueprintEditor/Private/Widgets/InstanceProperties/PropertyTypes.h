#pragma once

#include "CoreMinimal.h"

class FProperty;
class FJsonValue;
class FJsonObject;

namespace AutoBlueprint::InstanceProperties
{
	enum class EKind : uint8
	{
		Unsupported, Boolean, Int32, Int64, Float, Double, String, Name, Enum,
		Vector2D, Margin, Color, LinearColor, Asset, Brush, Text,
		Struct, Array, Set, Map, Class
	};

	TSharedPtr<FJsonValue> IndexDefault(const FProperty& Field, const void* Address);
	bool IsProjectType(const UStruct& Owner);
	EKind KindOf(const FProperty& Field);
	bool Decimal(const FString& Text, int64& Out);
	bool CanAssign(EKind Kind);
	void CollectEnumValues(const FProperty& Field, FJsonObject& Description);
	const UEnum* EnumOf(const FProperty& Field);
	bool Selectable(const UEnum& Enum, int32 Index);
	bool AcceptsAsset(const FProperty& Field, const FString& Type);
}
