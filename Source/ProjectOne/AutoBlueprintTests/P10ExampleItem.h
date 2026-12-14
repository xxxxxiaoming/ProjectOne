#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "P10ExampleItem.generated.h"

class UTreeView;

// Data used by the P10 runtime example; generated lists accept any project UObject item.
UCLASS(BlueprintType)
class UP10ExampleItem : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadWrite, Category = "P10 Example")
	FString Label;

	UPROPERTY(BlueprintReadWrite, Category = "P10 Example")
	TArray<TObjectPtr<UP10ExampleItem>> Children;

	UFUNCTION(BlueprintCallable, Category = "P10 Example")
	void SupplyTreeChildren(UTreeView* View);

private:
	void GetChildren(UObject* Item, TArray<UObject*>& OutChildren);
};
