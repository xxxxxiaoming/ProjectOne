#pragma once

#include "CoreMinimal.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"

namespace AutoBlueprint
{
	// Read the UI language when creating a menu or prompt. The regional format may differ.
	inline const TCHAR* Ui(const TCHAR* English, const TCHAR* Chinese)
	{
		const FCultureRef Language = FInternationalization::Get().GetCurrentLanguage();

		return Language->GetTwoLetterISOLanguageName() == TEXT("zh") ? Chinese : English;
	}

	inline FText UiText(const TCHAR* English, const TCHAR* Chinese)
	{
		return FText::FromString(Ui(English, Chinese));
	}
}
