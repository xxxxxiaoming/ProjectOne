#pragma once
#include "CoreMinimal.h"
#include "AutoBlueprintTypes.h"
#include "Layout/LayoutSpec.h"
class FJsonObject;
namespace AutoBlueprint
{
	bool IsWritableLayoutPath(const FString& Relative);
	bool ParseLayoutDocument(const FString& Json, TSharedPtr<FJsonObject>& Document, FAutoBlueprintValidationResult& Result);
	// Validates structure and node semantics on a scratch document, allowing existing target packages.
	bool ValidateWritebackDocument(const TSharedPtr<FJsonObject>& Document, FAutoBlueprintValidationResult& Result, FLayoutSpec& Exported);
	// Main thread, read-only preflight. OutLayout is assigned only on complete success.
	FAutoBlueprintValidationResult ValidateLayoutJson(const FString& Json, FLayoutSpec& OutLayout);
	bool ReadLayoutFile(const FString& RelativePath, FString& OutJson, FAutoBlueprintValidationResult& Result);
	/** Read and validate the same bounded bytes later passed to the texture factory; does not write assets. */
	bool ReadValidatedSourceImage(const FString& RelativePath, const FString& JsonPath, FString& Full,
		TArray<uint8>& Bytes, FAutoBlueprintValidationResult& Result);
}
