#include "Assets/ResourceType.h"

#include "Engine/Texture2D.h"
#include "Internationalization/StringTable.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"

namespace AutoBlueprint
{
	FString ResourceType(const UObject& Asset)
	{
		if (Asset.IsA<UTexture2D>())
		{
			return TEXT("Texture2D");
		}

		if (Asset.IsA<UMaterial>())
		{
			return TEXT("Material");
		}

		if (Asset.IsA<UMaterialInstanceConstant>())
		{
			return TEXT("MaterialInstanceConstant");
		}

		if (Asset.IsA<UStringTable>())
		{
			return TEXT("StringTable");
		}

		return FString();
	}

	FString MaterialDomainName(const UObject& Asset)
	{
		const UMaterialInterface* Current = Cast<UMaterialInterface>(&Asset);
		TSet<const UMaterialInterface*> Seen;

		// GetMaterial can supply a fallback material even when the parent is missing.
		while (const UMaterialInstance* Instance = Cast<UMaterialInstance>(Current))
		{
			if (Seen.Contains(Instance))
			{
				return FString();
			}

			Seen.Add(Instance);
			Current = Instance->Parent.Get();
		}

		const UMaterial* Base = Cast<UMaterial>(Current);

		if (!Base)
		{
			return FString();
		}

		switch (Base->MaterialDomain)
		{
		case MD_Surface:
			return TEXT("Surface");
		case MD_DeferredDecal:
			return TEXT("DeferredDecal");
		case MD_LightFunction:
			return TEXT("LightFunction");
		case MD_Volume:
			return TEXT("Volume");
		case MD_PostProcess:
			return TEXT("PostProcess");
		case MD_UI:
			return TEXT("UI");
		case MD_RuntimeVirtualTexture:
			return TEXT("RuntimeVirtualTexture");
		default:
			return FString();
		}
	}

	bool MatchesResourceUse(const FString& Type, const FString& Domain, EResourceUse Use)
	{
		const bool bInstance = Type == TEXT("MaterialInstanceConstant");
		const bool bMaterial = Type == TEXT("Material") || bInstance;

		switch (Use)
		{
		case EResourceUse::Texture:
			return Type == TEXT("Texture2D");
		case EResourceUse::Material:
			return bMaterial;
		case EResourceUse::MaterialInstance:
			return bInstance;
		case EResourceUse::Brush:
			return Type == TEXT("Texture2D") || (bMaterial && Domain == TEXT("UI"));
		case EResourceUse::StringTable:
			return Type == TEXT("StringTable");
		default:
			return false;
		}
	}
}
