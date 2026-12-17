#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AutoBlueprintIndexSettings.generated.h"

UCLASS(Config=Game, DefaultConfig)
class UAutoBlueprintIndexSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(Config)
	TArray<FString> IncludeDirectories;

	UPROPERTY(Config)
	TArray<FString> ExcludeDirectories;

	virtual FName GetCategoryName() const override;
	virtual FText GetSectionText() const override;
	virtual FText GetSectionDescription() const override;
	virtual TSharedPtr<SWidget> GetCustomSettingsWidget() const override;

private:
	// The Settings module keeps only a weak reference to a custom page.
	mutable TSharedPtr<SWidget> SettingsPage;
};

namespace AutoBlueprint::AssetIndex
{
	struct FScope
	{
		TArray<FString> Include;
		TArray<FString> Exclude;

		bool Normalize();
		bool Contains(const FString& ObjectPath) const;
		bool Expands(const FScope& Previous) const;
		bool IsCurrent() const;
	};

	bool ReadScope(FScope& Scope);
}
