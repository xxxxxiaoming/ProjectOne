#include "AssetIndex/TextureIndex.h"

#include "AssetIndex/AutoBlueprintIndexSettings.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AutoBlueprintLog.h"
#include "AutoBlueprintText.h"
#include "EditorFramework/AssetImportData.h"
#include "Engine/Texture2D.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"

namespace AutoBlueprint::AssetIndex
{
	static void ReadImport(const FAssetImportInfo& Import, const FString& Package, FTextureRecord& Record)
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

	FTextureRecord DescribeTexture(const UTexture2D& Texture)
	{
		FTextureRecord Record;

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

	static bool ReadDiskTexture(const FAssetData& Asset, FTextureRecord& Record)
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

			FTextureRecord Record;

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

	void FTextureListener::Start()
	{
		UPackage::PackageSavedWithContextEvent.AddRaw(this, &FTextureListener::AfterSave);
	}

	void FTextureListener::Stop()
	{
		UPackage::PackageSavedWithContextEvent.RemoveAll(this);
		FTSTicker::RemoveTicker(TickHandle);
		TickHandle.Reset();
		Flush();
	}

	void FTextureListener::AfterSave(const FString& Filename, UPackage* Package, FObjectPostSaveContext Context)
	{
		if (!IsInGameThread() || !Package || !Context.SaveSucceeded() || !Context.IsUpdatingLoadedPath()
			|| Context.IsCooking() || Context.IsProceduralSave() || (Context.GetSaveFlags() & (SAVE_FromAutosave | SAVE_KeepDirty))
			|| !Package->GetName().StartsWith(TEXT("/Game/")))
		{
			return;
		}

		const UTexture2D* Texture = Cast<UTexture2D>(Package->FindAssetInPackage());

		if (!Texture || Texture->GetClass() != UTexture2D::StaticClass() || !Texture->IsAsset())
		{
			return;
		}

		// Copy values now. A later tick may see a different, unsaved editor state.
		Pending.Add(Texture->GetPathName(), DescribeTexture(*Texture));

		if (!TickHandle.IsValid())
		{
			TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FTextureListener::Tick));
		}
	}

	bool FTextureListener::Tick(float)
	{
		if (GIsSavingPackage || IsGarbageCollecting())
		{
			// keep this callback, call it next tick.
			return true;
		}

		TickHandle.Reset();
		Flush();
		
		// delete this callback.
		return false;
	}

	void FTextureListener::Flush()
	{
		if (Pending.IsEmpty())
		{
			return;
		}

		FScope Scope;
		FRecords Batch = MoveTemp(Pending);
		FString Error;

		if (!ReadScope(Scope))
		{
			UE_LOG(LogAutoBlueprint, Warning, TEXT("%s"), Ui(TEXT("Textures saved. Invalid index settings in Config/DefaultGame.ini."),
				TEXT("贴图已保存。Config/DefaultGame.ini 中的索引设置无效。")));
			return;
		}

		for (auto It = Batch.CreateIterator(); It; ++It)
		{
			if (!Scope.Contains(It.Key()))
			{
				It.RemoveCurrent();
			}
		}

		if (!Batch.IsEmpty() && !MergeSaved(IndexFilename(), Batch, Error))
		{
			UE_LOG(LogAutoBlueprint, Warning, TEXT("%s %s %s"), Ui(TEXT("Textures saved. Index update failed."),
				TEXT("贴图已保存，索引更新失败。")), *IndexFilename(), *Error);
		}
	}
}
