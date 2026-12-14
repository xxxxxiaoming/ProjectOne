#pragma once

#include "CoreMinimal.h"

namespace AutoBlueprint::AssetIndex
{
	struct FTextureRecord
	{
		FString SourceFile;
		FString SourceHash;
		FIntPoint Size = FIntPoint::ZeroValue;

		// Only used while merging a newly observed import. Never persisted.
		bool bKnownImport = false;

		void MergeMissing(const FTextureRecord& Previous);
		FString ChangesFrom(const FTextureRecord& Previous) const;
	};

	using FRecords = TMap<FString, FTextureRecord>;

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
