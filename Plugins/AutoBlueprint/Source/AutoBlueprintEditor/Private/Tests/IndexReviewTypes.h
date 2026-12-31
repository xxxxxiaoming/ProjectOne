#pragma once

#include "CoreMinimal.h"
#include "Engine/Texture2D.h"
#include "Blueprint/UserWidget.h"
#include "Styling/SlateBrush.h"
#include "IndexReviewTypes.generated.h"

USTRUCT()
struct FIndexReviewCost
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Index")
	float Price_With_Underscores = 10;
};

USTRUCT()
struct FIndexReviewHidden
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category="Index")
	int32 Internal = 42;
};

USTRUCT()
struct FIndexReviewUnsupported
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Index")
	int16 SmallNumber = 2;
};

USTRUCT()
struct FIndexReviewMixed
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Index")
	int32 Stock = 1;

	UPROPERTY(EditAnywhere, Category="Index")
	FDateTime Unsupported = FDateTime(0);
};

USTRUCT()
struct FIndexReviewStyle
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Index")
	FSlateBrush Brush;
};

UCLASS(Abstract)
class UIndexReviewWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Index")
	FIndexReviewCost Cost;

	UPROPERTY(EditAnywhere, Category="Index")
	FIndexReviewHidden Hidden;

	UPROPERTY(EditAnywhere, Category="Index")
	FIndexReviewMixed Mixed;

	UPROPERTY(EditAnywhere, Category="Index")
	FIndexReviewUnsupported UnsupportedOnly;

	UPROPERTY(EditAnywhere, Category="Index")
	TArray<FIndexReviewMixed> Rows;

	UPROPERTY(EditAnywhere, Category="Index")
	TSet<FName> TagsForTest;

	UPROPERTY(EditAnywhere, Category="Index")
	TMap<int32, FIndexReviewCost> Prices;

	UPROPERTY(EditAnywhere, Category="Index")
	TSubclassOf<UUserWidget> Popup;

	UPROPERTY(EditAnywhere, Category="Index")
	TObjectPtr<UWidget> TargetWidget;

	UPROPERTY(EditAnywhere, Category="Index", meta=(BindWidget))
	TObjectPtr<UWidget> InternalLabel;

	UPROPERTY(EditAnywhere, Category="Index")
	FSlateBrush TestBrush;

	UPROPERTY(EditAnywhere, Category="Index")
	TArray<FSlateBrush> ButtonStyles;

	UPROPERTY(EditAnywhere, Category="Index")
	FIndexReviewStyle StyleForTest;

	UPROPERTY(EditAnywhere, Category="Index")
	TMap<int32, FSlateBrush> StylesById;

	UPROPERTY(EditAnywhere, Category="Index")
	TArray<FIndexReviewStyle> StyleRows;

	UPROPERTY(EditAnywhere, Category="Index")
	FText TestText;

	UPROPERTY(EditAnywhere, Category="Index")
	TObjectPtr<UTexture2D> TestAsset;
};
