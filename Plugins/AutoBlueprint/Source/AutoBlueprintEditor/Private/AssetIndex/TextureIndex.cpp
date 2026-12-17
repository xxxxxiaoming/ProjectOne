#include "AssetIndex/TextureIndex.h"

#include "AssetIndex/AutoBlueprintIndexSettings.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "EditorFramework/AssetImportData.h"
#include "Engine/Texture2D.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"

namespace AutoBlueprint::AssetIndex
{
	static void ReadImport(const FAssetImportInfo& Import, const FString& Package, FIndexRecord& Record)
	{
		// A single source_file cannot describe multi-file imports.
		if (Import.SourceFiles.Num() != 1)
		{
			return;
		}

		const auto& Source = Import.SourceFiles[0];

		if (Source.FileHash.IsValid())
		{
			Record.SourceHash = LexToString(Source.FileHash).ToLower();
		}

		if (!Source.RelativeFilename.IsEmpty())
		{
			FString File = UAssetImportData::ResolveImportFilename(FStringView(Source.RelativeFilename), FStringView(Package));

			FPaths::NormalizeFilename(File);

			if (FPaths::FileExists(File) && FPaths::MakePathRelativeTo(File, *FPaths::GetProjectFilePath())
				&& FPaths::IsRelative(File) && !File.StartsWith(TEXT("../")) && !File.Contains(TEXT(":")))
			{
				Record.SourceFile = File;
			}
		}

		Record.bKnownImport = !Record.SourceFile.IsEmpty() || !Record.SourceHash.IsEmpty();
	}

	FIndexRecord DescribeTexture(const UTexture2D& Texture)
	{
		FIndexRecord Record;

		Record.Size = Texture.GetImportedSize();

		if (Record.Size.X <= 0 || Record.Size.Y <= 0)
		{
			Record.Size = FIntPoint(Texture.GetSizeX(), Texture.GetSizeY());
		}

		if (Texture.AssetImportData)
		{
			ReadImport(Texture.AssetImportData->GetSourceData(), Texture.GetOutermost()->GetName(), Record);
		}

		return Record;
	}

	static bool ReadDiskTexture(const FAssetData& Asset, FIndexRecord& Record)
	{
		const FString Package = Asset.PackageName.ToString();
		FString Dimensions;
		FString Width;
		FString Height;
		FString Json;

		if (!FPackageName::DoesPackageExist(Package))
		{
			return false;
		}

		if (Asset.GetTagValue(TEXT("Dimensions"), Dimensions) && Dimensions.Split(TEXT("x"), &Width, &Height)
			&& LexTryParseString(Record.Size.X, *Width) && LexTryParseString(Record.Size.Y, *Height)
			&& Record.Size.X > 0 && Record.Size.Y > 0 && Asset.GetTagValue(UObject::SourceFileTagName(), Json))
		{
			const TOptional<FAssetImportInfo> Info = FAssetImportInfo::FromJson(Json);

			if (Info.IsSet())
			{
				ReadImport(Info.GetValue(), Package, Record);
				return true;
			}
		}

		// Old assets may lack registry tags. Never publish an editor's unsaved changes.
		const UTexture2D* Texture = Cast<UTexture2D>(Asset.GetAsset());

		if (!Texture || Texture->GetOutermost()->IsDirty() || Texture->GetPathName() != Asset.GetObjectPathString())
		{
			return false;
		}

		Record = DescribeTexture(*Texture);
		return true;
	}

	static IAssetRegistry& Registry()
	{
		return FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	}

	bool WaitForRegistry()
	{
		IAssetRegistry& AssetsRegistry = Registry();

		AssetsRegistry.WaitForCompletion();
		return !AssetsRegistry.IsLoadingAssets();
	}

	bool ScanTextures(const FScope& Scope, FRecords& Found, TArray<FString>& Unreadable)
	{
		FARFilter Filter;
		TArray<FAssetData> Assets;
		IAssetRegistry& AssetsRegistry = Registry();

		for (const FString& Directory : Scope.Include)
		{
			Filter.PackagePaths.Add(FName(*Directory.LeftChop(1)));
		}

		Filter.bRecursivePaths = true;
		Filter.bIncludeOnlyOnDiskAssets = true;
		Filter.ClassPaths.Add(UTexture2D::StaticClass()->GetClassPathName());

		if (AssetsRegistry.IsLoadingAssets() || !AssetsRegistry.GetAssets(Filter, Assets))
		{
			return false;
		}

		for (const FAssetData& Asset : Assets)
		{
			const FString Path = Asset.GetObjectPathString();

			if (!Scope.Contains(Path))
			{
				continue;
			}

			FIndexRecord Record;

			if (ReadDiskTexture(Asset, Record))
			{
				Found.Add(Path, MoveTemp(Record));
			}
			else
			{
				Unreadable.Add(Path);
			}
		}

		return true;
	}

	bool IsStaleIndexEntry(const FString& ObjectPath)
	{
		const FString Package = FPackageName::ObjectPathToPackageName(ObjectPath);

		if (!FPackageName::DoesPackageExist(Package))
		{
			return true;
		}

		// After an asset is moved or renamed, the old package may still exist
		// but contain a redirector, making the original index entry stale.
		// Preserve the index entry if the asset type cannot be determined.
		const FAssetData Asset = Registry().GetAssetByObjectPath(FSoftObjectPath(ObjectPath), true);

		return Asset.IsValid() && Asset.IsRedirector();
	}
}
