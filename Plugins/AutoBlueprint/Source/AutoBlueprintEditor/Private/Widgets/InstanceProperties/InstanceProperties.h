#pragma once

#include "CoreMinimal.h"

class FProperty;
class FJsonObject;
class UUserWidget;
struct FAutoBlueprintDiagnostic;
struct FAutoBlueprintValidationResult;

namespace AutoBlueprint
{
	class FResolvedResources;
	struct FLayoutNode;

	namespace LayoutTemplate
	{
		struct FResourceReferences;
	}

	struct FInstanceReport
	{
		int32 Written = 0;
		TMap<FName, TSet<FName>> Skipped;
		TArray<FString> Warnings;

		bool IsSkipped(FName Widget, FName Field) const;
		void Published(const FString& Blueprint, const FString& File) const;
		FString Summary(const FString& File) const;
	};

	namespace InstanceProperties
	{
		bool CanBeExposed(const FProperty& Field);
		void Describe(const FProperty& Field, FJsonObject& Description);
		void Validate(const FLayoutNode& Node, const TMap<FString, FString>& Aliases, FAutoBlueprintValidationResult& Result);
		bool Apply(UUserWidget& Widget, const FLayoutNode& Node, const FResolvedResources& Resources,
			TArray<FAutoBlueprintDiagnostic>& Diagnostics);
		bool Write(UUserWidget& Widget, FJsonObject& Node, LayoutTemplate::FResourceReferences& References,
			FInstanceReport& Report, FString& Error);
	}
}
