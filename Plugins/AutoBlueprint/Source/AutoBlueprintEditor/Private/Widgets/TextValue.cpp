#include "Widgets/AppearanceValues.h"

#include "Assets/ResolvedResources.h"
#include "Dom/JsonObject.h"
#include "Internationalization/StringTable.h"
#include "Internationalization/StringTableCore.h"
#include "Internationalization/TextPackageNamespaceUtil.h"
#include "Internationalization/TextNamespaceUtil.h"
#include "Layout/LayoutSpec.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "Writeback/WidgetAppearance.h"

namespace AutoBlueprint::Appearance
{
	bool IsText(const FLayoutValue& Value)
	{
		// The schema already checked the mutually exclusive object shapes.
		return Value.Kind == ELayoutValueKind::String || Value.Fields.Contains(TEXT("key"));
	}

	FText ReadText(const FLayoutValue& Value, const FResolvedResources& Resources, UPackage* Package)
	{
		if (Value.Kind == ELayoutValueKind::String)
		{
			return FText::AsCultureInvariant(Value.String);
		}

		const FString& Key = Value.Fields.FindChecked(TEXT("key"))->String;

		if (const auto* Alias = Value.Fields.Find(TEXT("string_table")))
		{
			const UStringTable* Table = CastChecked<UStringTable>(Resources.GetAsset((*Alias)->String));

			return FText::FromStringTable(Table->GetStringTableId(), Key);
		}

		FString Namespace = Value.Fields.FindChecked(TEXT("namespace"))->String;

#if USE_STABLE_LOCALIZATION_KEYS
		// Only the destination asset owns a package namespace. Fidelity uses a transient tree.
		if (Package && Package != GetTransientPackage())
		{
			Namespace = TextNamespaceUtil::BuildFullNamespace(Namespace, TextNamespaceUtil::EnsurePackageNamespace(Package), true);
		}
#endif

		return FText::ChangeKey(Namespace, Key, FText::FromString(Value.Fields.FindChecked(TEXT("source"))->String));
	}

	static FString TextNamespace(const FText& Text)
	{
		return TextNamespaceUtil::StripPackageNamespace(FTextInspector::GetNamespace(Text).Get(FString()));
	}

	bool SameText(const FText& A, const FText& B)
	{
		FName IdA;
		FName IdB;
		FString KeyA;
		FString KeyB;
		const bool bTableA = FTextInspector::GetTableIdAndKey(A, IdA, KeyA);
		const bool bTableB = FTextInspector::GetTableIdAndKey(B, IdB, KeyB);

		if (bTableA || bTableB)
		{
			return bTableA && bTableB && IdA == IdB && KeyA.Equals(KeyB, ESearchCase::CaseSensitive);
		}

		const FString* SourceA = FTextInspector::GetSourceString(A);
		const FString* SourceB = FTextInspector::GetSourceString(B);

		if (!SourceA || !SourceB)
		{
			return A.IdenticalTo(B);
		}

		return SourceA->Equals(*SourceB, ESearchCase::CaseSensitive)
			&& TextNamespace(A).Equals(TextNamespace(B), ESearchCase::CaseSensitive)
			&& FTextInspector::GetKey(A).Get(FString()).Equals(FTextInspector::GetKey(B).Get(FString()), ESearchCase::CaseSensitive);
	}

	TSharedPtr<FJsonValue> WriteText(const FText& Text, LayoutTemplate::FResourceReferences& References)
	{
		const auto Object = MakeShared<FJsonObject>();
		FName Id;
		FString Key;

		if (FTextInspector::GetTableIdAndKey(Text, Id, Key))
		{
			const FString Path = Id.ToString();
			const UStringTable* Table = Path.StartsWith(TEXT("/Game/")) ? LoadObject<UStringTable>(nullptr, *Path) : nullptr;
			FString Source;

			if (!Table || !Table->IsAsset() || Table->GetStringTableId() != Id
				|| !FPackageName::DoesPackageExist(Table->GetOutermost()->GetName())
				|| !Table->GetStringTable()->GetSourceString(Key, Source))
			{
				return nullptr;
			}

			Object->SetStringField(TEXT("string_table"), References.Reference(Table->GetPathName(), TEXT("StringTable")));
			Object->SetStringField(TEXT("key"), Key);
			return MakeShared<FJsonValueObject>(Object);
		}

		const FString* Source = FTextInspector::GetSourceString(Text);

		if (Text.IsFromStringTable() || Text.IsTransient())
		{
			return nullptr;
		}

		Key = FTextInspector::GetKey(Text).Get(FString());

		if (Key.IsEmpty())
		{
			if (!Source && !Text.IsEmpty())
			{
				return nullptr;
			}

			return MakeShared<FJsonValueString>(Source ? *Source : FString());
		}

		if (!Source)
		{
			return nullptr;
		}

		Object->SetStringField(TEXT("namespace"), TextNamespace(Text));
		Object->SetStringField(TEXT("key"), Key);
		Object->SetStringField(TEXT("source"), *Source);
		return MakeShared<FJsonValueObject>(Object);
	}
}
