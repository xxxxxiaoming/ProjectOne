#include "AssetIndex/ResourceIndex.h"

#include "AssetIndex/AutoBlueprintIndexSettings.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Assets/ResourceType.h"
#include "Dom/JsonObject.h"
#include "Internationalization/StringTable.h"
#include "Internationalization/StringTableCore.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"

namespace AutoBlueprint::AssetIndex
{
	FString TableFile(const FString& Path)
	{
		const FString Package = FPackageName::ObjectPathToPackageName(Path);

		return TEXT("UIBlueprintResources/StringTables/") + Package.RightChop(6) + TEXT(".json");
	}

	bool ValidResourceProperties(const FString& Path, const FIndexRecord& Item)
	{
		const FJsonObject& Props = *Item.Properties;

		if (Item.Type.Equals(TEXT("StringTable"), ESearchCase::CaseSensitive))
		{
			const FString Package = FPackageName::ObjectPathToPackageName(Path);

			return Path.Equals(Package + TEXT(".") + FPackageName::GetLongPackageAssetName(Package), ESearchCase::CaseSensitive)
				&& Props.Values.Num() == 2 && Props.HasTypedField<EJson::String>(TEXT("namespace"))
				&& Props.HasTypedField<EJson::String>(TEXT("entries_file"))
				&& Props.GetStringField(TEXT("entries_file")).Equals(TableFile(Path), ESearchCase::CaseSensitive);
		}

		const bool bInstance = Item.Type.Equals(TEXT("MaterialInstanceConstant"), ESearchCase::CaseSensitive);

		if ((!bInstance && !Item.Type.Equals(TEXT("Material"), ESearchCase::CaseSensitive))
			|| !Props.HasTypedField<EJson::String>(TEXT("material_domain")) || Props.Values.Num() != (bInstance ? 2 : 1))
		{
			return false;
		}

		const FString Domain = Props.GetStringField(TEXT("material_domain"));
		const TArray<FString> Domains = { TEXT("Surface"), TEXT("DeferredDecal"), TEXT("LightFunction"),
			TEXT("Volume"), TEXT("PostProcess"), TEXT("UI"), TEXT("RuntimeVirtualTexture") };

		if (!Domains.ContainsByPredicate([&Domain](const FString& Expected)
		{
			return Domain.Equals(Expected, ESearchCase::CaseSensitive);
		}))
		{
			return false;
		}

		if (!bInstance)
		{
			return true;
		}

		if (!Props.HasTypedField<EJson::String>(TEXT("parent")))
		{
			return false;
		}

		const FString Parent = Props.GetStringField(TEXT("parent"));

		return Parent.StartsWith(TEXT("/")) && Parent.Contains(TEXT(".")) && !Parent.Contains(TEXT(":"))
			&& FPackageName::IsValidObjectPath(Parent);
	}

	static FString EncodeEntries(const UStringTable& Asset)
	{
		TArray<TPair<FString, FString>> Values;

		Asset.GetStringTable()->EnumerateSourceStrings([&Values](const FString& Key, const FString& Source)
		{
			Values.Emplace(Key, Source);
			return true;
		});

		Values.Sort([](const auto& A, const auto& B)
		{
			return A.Key.Compare(B.Key, ESearchCase::CaseSensitive) < 0;
		});

		FString Json;
		const auto Writer = TJsonWriterFactory<>::Create(&Json);

		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("version"), 1);
		Writer->WriteValue(TEXT("object_path"), Asset.GetPathName());
		Writer->WriteObjectStart(TEXT("entries"));

		for (const auto& Pair : Values)
		{
			Writer->WriteValue(Pair.Key, Pair.Value);
		}

		Writer->WriteObjectEnd();
		Writer->WriteObjectEnd();
		Writer->Close();

		return Json.Replace(TEXT("\r\n"), TEXT("\n")) + TEXT("\n");
	}

	bool DescribeResource(const UObject& Asset, FIndexRecord& Out)
	{
		const FString Path = Asset.GetPathName();

		Out.Entries.Reset();
		Out.Type = ResourceType(Asset);
		Out.Properties = MakeShared<FJsonObject>();

		if (const UStringTable* Table = Cast<UStringTable>(&Asset))
		{
			Out.Properties->SetStringField(TEXT("namespace"), Table->GetStringTable()->GetNamespace());
			Out.Properties->SetStringField(TEXT("entries_file"), TableFile(Path));
			Out.Entries = EncodeEntries(*Table);
		}
		else
		{
			Out.Properties->SetStringField(TEXT("material_domain"), MaterialDomainName(Asset));

			if (const UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(&Asset))
			{
				if (!Instance->Parent)
				{
					return false;
				}

				Out.Properties->SetStringField(TEXT("parent"), Instance->Parent->GetPathName());
			}
		}

		return ValidResourceProperties(Path, Out);
	}

	bool ScanResources(const FScope& Scope, FRecords& Found, TArray<FString>& Unreadable)
	{
		FARFilter Filter;
		TArray<FAssetData> Assets;
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();

		for (const FString& Directory : Scope.Include)
		{
			Filter.PackagePaths.Add(FName(*Directory.LeftChop(1)));
		}

		Filter.bRecursivePaths = true;
		Filter.bIncludeOnlyOnDiskAssets = true;
		Filter.ClassPaths.Add(UMaterial::StaticClass()->GetClassPathName());
		Filter.ClassPaths.Add(UMaterialInstanceConstant::StaticClass()->GetClassPathName());
		Filter.ClassPaths.Add(UStringTable::StaticClass()->GetClassPathName());

		if (Registry.IsLoadingAssets() || !Registry.GetAssets(Filter, Assets))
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

			const UObject* Object = FPackageName::DoesPackageExist(Asset.PackageName.ToString()) ? Asset.GetAsset() : nullptr;
			FIndexRecord Item;

			if (!Object || Object->GetOutermost()->IsDirty() || !Object->GetPathName().Equals(Path, ESearchCase::CaseSensitive)
				|| !DescribeResource(*Object, Item))
			{
				Unreadable.Add(Path);
				continue;
			}

			Found.Add(Path, MoveTemp(Item));
		}

		return true;
	}
}
