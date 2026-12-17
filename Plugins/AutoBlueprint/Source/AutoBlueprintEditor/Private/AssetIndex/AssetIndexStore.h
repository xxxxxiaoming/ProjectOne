#pragma once

#include "CoreMinimal.h"

class FJsonObject;

namespace AutoBlueprint::AssetIndex
{
	struct FIndexRecord
	{
		// Set only for Widget Blueprints. Collected properties are snapshots, never UObject references.
		TSharedPtr<FJsonObject> WidgetProperties;
		bool bReusable = false;

		FString SourceFile;
		FString SourceHash;
		FIntPoint Size = FIntPoint::ZeroValue;

		// Only used while merging a newly observed import. Never persisted.
		bool bKnownImport = false;

		void MergeMissing(const FIndexRecord& Previous);
		FString ChangesFrom(const FIndexRecord& Previous) const;
	};

	using FRecords = TMap<FString, FIndexRecord>;

	struct FSnapshot
	{
		bool bExists = false;
		TArray<uint8> Bytes;
		FRecords Records;

		bool Matches(const FString& File) const;
	};

	enum class EWriteResult
	{
		Success,
		Changed,
		Failed
	};

	FString IndexFilename();
	bool ReadIndex(const FString& File, FSnapshot& Snapshot, FString& Error);
	EWriteResult WriteIndex(const FString& File, const FSnapshot& Original, const FRecords& Updated, FString& Error);
	bool MergeSaved(const FString& File, const FRecords& Saved, FString& Error);
}
