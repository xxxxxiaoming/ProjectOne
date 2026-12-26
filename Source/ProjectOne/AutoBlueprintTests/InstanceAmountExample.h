#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Layout/Margin.h"
#include "Styling/SlateBrush.h"
#include "InstanceAmountExample.generated.h"

class USoundBase;
class UTexture2D;
class UMaterialInterface;

UENUM(BlueprintType)
enum class EAmountExampleStyle : uint8
{
	Normal,
	Emphasis UMETA(DisplayName = "Highlighted"),
	Internal UMETA(Hidden)
};

// Runtime fixture for the three-button example. It has no dependency on editor code.
UCLASS()
class UInstanceAmountExample : public UUserWidget
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	int32 Amount = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	int64 TransactionId = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	EAmountExampleStyle AmountStyle = EAmountExampleStyle::Normal;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	bool bAmountEnabled = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	float AmountScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	double AmountRate = 1.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	FString AmountCaption;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	FText AmountTitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	FSlateBrush AmountBrush;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	FName AmountKey;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	FVector2D AmountOffset = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	FColor AmountColor = FColor::White;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	FMargin AmountPadding;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	FLinearColor AmountTint = FLinearColor::White;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	TObjectPtr<UTexture2D> AmountIcon;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	TObjectPtr<UMaterialInterface> AmountMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	TArray<TObjectPtr<USoundBase>> ClickSounds;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Amount Example")
	TObjectPtr<UWidget> TargetWidget;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Amount Example")
	int32 ReadOnlyAmount = 0;

protected:
	virtual void NativePreConstruct() override;
};
