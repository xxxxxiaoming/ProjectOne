#include "InstanceAmountExample.h"

#include "Components/TextBlock.h"

void UInstanceAmountExample::NativePreConstruct()
{
	Super::NativePreConstruct();

	if (UTextBlock* Label = Cast<UTextBlock>(GetWidgetFromName(TEXT("AmountLabel"))))
	{
		Label->SetText(FText::AsNumber(Amount));
	}
}
