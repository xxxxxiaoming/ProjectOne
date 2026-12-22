#pragma once
#include "CoreMinimal.h"
#include "UObject/Class.h"
#include "UObject/StrongObjectPtr.h"
namespace AutoBlueprint
{
	// Validated property values retain their protocol type, without exposing JSON to builders.
	enum class ELayoutValueKind : uint8 { String, Number, Boolean, Array, Object, Null };
	struct FLayoutValue
	{
		ELayoutValueKind Kind = ELayoutValueKind::Object;
		FString String;
		double Number = 0;
		bool bBoolean = false;
		TArray<FLayoutValue> Elements;
		TMap<FString, TSharedPtr<FLayoutValue>> Fields;
	};
	struct FLayoutNode
	{
		FName Name;
		FString Type;
		bool bIsVariable = false;
		FString JsonPath;
		FString ClassPath;
		FString EntryClassPath;
		TStrongObjectPtr<UClass> ReferencedClass;
		FString SlotType;
		FLayoutValue Slot;
		FLayoutValue InstanceProperties;
		FLayoutValue Properties;
		TArray<FLayoutNode> Children;
	};
	struct FLayoutResource
	{
		FString AssetType = TEXT("Texture2D");
		FString Alias;
		FString ObjectPath;
		FString SourceFile;
		FString PackagePath;
	};
	struct FLayoutSpec
	{
		int32 SchemaVersion = 1;
		FString PackagePath;
		TOptional<FString> Description;
		TOptional<TArray<FString>> Tags;
		FVector2D DesignSize = FVector2D::ZeroVector;
		TArray<FLayoutResource> Resources;
		FLayoutNode Root;
	};
}
