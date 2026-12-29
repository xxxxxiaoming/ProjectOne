#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"

class FJsonValue;
struct FAutoBlueprintDiagnostic;

namespace AutoBlueprint
{
	class FResolvedResources;
	struct FLayoutSpec;
	struct FLayoutValue;

	namespace LayoutTemplate
	{
		struct FResourceReferences;
	}

	namespace Appearance
	{
		bool Validate(const FLayoutSpec& Layout, TArray<FAutoBlueprintDiagnostic>& Diagnostics,
			const FResolvedResources* Loaded = nullptr);
		bool IsText(const FLayoutValue& Value);
		bool IsBrush(const FLayoutValue& Value);
		FText ReadText(const FLayoutValue& Value, const FResolvedResources& Resources, UPackage* Package);
		FSlateBrush ReadBrush(const FLayoutValue& Value, const FResolvedResources& Resources,
			const FSlateBrush& Base, bool bInstance = false);
		bool SameText(const FText& A, const FText& B);
		bool IsTableColor(const FSlateColor& Color);
		FString TableError();
		bool IsFixedColor(const FSlateColor& Color);
		FSlateBrush BrushForComparison(FSlateBrush Copy);
		bool SameBrush(const FSlateBrush& A, const FSlateBrush& B);
		TSharedPtr<FJsonValue> WriteText(const FText& Text, LayoutTemplate::FResourceReferences& References);
		TSharedPtr<FJsonValue> WriteBrush(const FSlateBrush& Brush, const FSlateBrush* Base,
			LayoutTemplate::FResourceReferences& References, FString* ColorError = nullptr);
	}
}
