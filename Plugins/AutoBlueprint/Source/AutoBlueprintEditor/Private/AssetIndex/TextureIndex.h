#pragma once

#include "AssetIndex/AssetIndexStore.h"
#include "Containers/Ticker.h"
#include "UObject/ObjectSaveContext.h"

class UTexture2D;

namespace AutoBlueprint::AssetIndex
{
	struct FScope;

	FTextureRecord DescribeTexture(const UTexture2D& Texture);
	bool WaitForRegistry();
	bool ScanTextures(const FScope& Scope, FRecords& Found, TArray<FString>& Unreadable);
	bool IsStaleIndexEntry(const FString& ObjectPath);

	class FTextureListener
	{
	public:
		void Start();
		void Stop();

	private:
		void AfterSave(const FString& Filename, UPackage* Package, FObjectPostSaveContext Context);
		bool Tick(float DeltaTime);
		void Flush();

		FRecords Pending;
		FTSTicker::FDelegateHandle TickHandle;
	};
}
