#pragma once

#include "CoreMinimal.h"

class FJsonObject;

namespace AutoBlueprint::AssetIndex
{
	struct FIndexRecord
	{
		FString Type = TEXT("Texture2D");
		// Only populated when observing a saved string table. Never embedded in the main index.
		FString Entries;
		TSharedPtr<FJsonObject> Properties;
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
		int32 Version = 0;
		bool bExists = false;
		TArray<uint8> Bytes;
		FRecords Records;

		bool Matches(const FString& File) const;
	};

	struct FTableWrite
	{
		FString File;
		FSnapshot Before;
		TArray<uint8> Bytes;
	};

	struct FTableWrites
	{
		TArray<FTableWrite> Files;
		TArray<FString> Changes;

		bool Prepare(const FString& File, const FRecords& Found, FString& Error);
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
	EWriteResult WriteIndex(const FString& File, const FSnapshot& Original, const FRecords& Updated, FString& Error,
		const FTableWrites& Tables = FTableWrites());
	bool MergeSaved(const FString& File, const FRecords& Saved, FString& Error);
}
