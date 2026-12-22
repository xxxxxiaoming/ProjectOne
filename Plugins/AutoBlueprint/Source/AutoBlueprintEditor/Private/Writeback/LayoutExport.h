#pragma once

#include "Widgets/InstanceProperties/InstanceProperties.h"
#include "CoreMinimal.h"

#include <filesystem>

class UWidgetBlueprint;
class FJsonObject;

namespace AutoBlueprint
{
	/** Zero means that the Designer has no usable explicit custom preview size. */
	FVector2D CustomLayoutSize(const UWidgetBlueprint& Blueprint);

	/** Export the current template without saving or binding the source asset. */
	bool ExportNewLayout(UWidgetBlueprint& Blueprint, const FString& Relative, const FString& TargetPackage,
		FVector2D FallbackSize, FString& Error, FInstanceReport* Published = nullptr);

	namespace WritebackFile
	{
		std::filesystem::path NativePath(const FString& Path);

		enum class ETarget
		{
			Existing,
			CreateOnly
		};

		bool BuildCandidate(UWidgetBlueprint& Blueprint, const TSharedRef<FJsonObject>& Document,
			ETarget Target, FString& Candidate, FString& Error, FInstanceReport& Report);
	}
}
