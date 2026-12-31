#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetIndex/AssetIndexActions.h"
#include "AssetIndex/IndexTypes.h"
#include "Engine/UserDefinedStruct.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/IndexReviewTypes.h"
#include "UObject/UnrealType.h"
#include "Widgets/InstanceProperties/InstanceProperties.h"
#include "Widgets/InstanceProperties/PropertyTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintIndexReviewTest,
	"AutoBlueprint.AssetIndex.ReviewCases", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintIndexReviewTest::RunTest(const FString& Parameters)
{
	using namespace AutoBlueprint::AssetIndex;

	const FString Directory = FPaths::ProjectPluginsDir() / TEXT("AutoBlueprint/Scripts/Tests/Fixtures");
	const FString Card = TEXT("/Game/UI/WBP_Card.WBP_Card");
	FSnapshot Sample;
	FString Error;
	FString Text;
	TArray<TSharedPtr<FJsonValue>> Cases;

	if (!ReadIndex(Directory / TEXT("AssetIndex-v3.json"), Sample, Error)
		|| !Sample.Records.Contains(Card)
		|| !FFileHelper::LoadFileToString(Text, *(Directory / TEXT("IndexReview.json")))
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Cases) || Cases.IsEmpty())
	{
		AddError(TEXT("Cannot read index test fixtures ") + Error);
		return false;
	}

	const auto Fields = Sample.Records.FindChecked(Card).Properties->GetObjectField(TEXT("exposed_properties"));

	for (const auto& Entry : Cases)
	{
		const auto& Case = Entry->AsObject();
		const FString Name = Case->GetStringField(TEXT("name"));

		Fields->SetObjectField(TEXT("Probe"), Case->GetObjectField(TEXT("field")));
		Error.Reset();

		const bool bValid = ValidateIndexTypes(Sample.Records, Sample.Types, Error);

		TestEqual(Name + Error, bValid, Case->GetBoolField(TEXT("valid")));

		if (!bValid)
		{
			TestTrue(Name, Error.Contains(TEXT("Probe")));
		}
	}

	Fields->RemoveField(TEXT("Probe"));

	FRecords Kept;
	TArray<FString> Removed;
	TSet<FString> Selected = { Card };
	auto Missing = [](const FString&) { return true; };

	Error.Reset();
	TestTrue(TEXT("Other component keeps shared types"),
		PlanIndexCleanup(Sample, Selected, Missing, Kept, Removed, Error) && Removed.IsEmpty());
	Selected.Add(TEXT("/Game/UI/WBP_CartItem.WBP_CartItem"));
	TestTrue(TEXT("Last references selected"),
		PlanIndexCleanup(Sample, Selected, Missing, Kept, Removed, Error) && Removed.Num() == 2);
	TestFalse(TEXT("Restored asset invalidates confirmation"),
		PlanIndexCleanup(Sample, Selected, [&](const FString& Path) { return Path != Card; }, Kept, Removed, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintIndexReflectionTest,
	"AutoBlueprint.AssetIndex.Reflection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintIndexReflectionTest::RunTest(const FString& Parameters)
{
	using namespace AutoBlueprint::AssetIndex;
	using namespace AutoBlueprint::InstanceProperties;

	FIndexTypes Types;
	FRecords Records;
	auto Fields = MakeShared<FJsonObject>();
	auto& Component = Records.Add(TEXT("ReviewWidget"));

	Component.Properties = MakeShared<FJsonObject>();
	Component.Properties->SetObjectField(TEXT("exposed_properties"), Fields);

	const UClass* Owner = UIndexReviewWidget::StaticClass();
	auto Describe = [&](const TCHAR* Name, EKind Expected, const void* Address, bool bDefaults)
	{
		const FProperty* Property = FindFProperty<FProperty>(Owner, FName(Name));
		auto Field = MakeShared<FJsonObject>();

		if (TestNotNull(Name, Property))
		{
			TestTrue(Name, KindOf(*Property) == Expected && !CanAssign(Expected));
			TestTrue(Name, DescribeIndexField(*Property, Address, *Field, Types));
			Field->SetStringField(TEXT("declaring_class"), Owner->GetPathName());
			Fields->SetObjectField(Name, Field);

			FString Error;

			if (!ValidateIndexTypes(Records, Types, Error))
			{
				AddError(Error);
			}

			TestFalse(Name, Field->GetBoolField(TEXT("assignable")));
			TestEqual(Name, Field->HasField(TEXT("defaults")), bDefaults);
		}

		return Field;
	};

	FIndexReviewCost Card;
	FIndexReviewCost Cart;

	Cart.Price_With_Underscores = 20;

	const auto First = Describe(TEXT("Cost"), EKind::Struct, &Card, true);
	const auto Second = Describe(TEXT("Cost"), EKind::Struct, &Cart, true);

	TestEqual(TEXT("Single shared cost definition"), Types.Num(), 1);
	if (!First->HasTypedField<EJson::Object>(TEXT("defaults")) || !Second->HasTypedField<EJson::Object>(TEXT("defaults")))
	{
		return false;
	}

	TestEqual(TEXT("Card"), First->GetObjectField(TEXT("defaults"))->GetNumberField(TEXT("Price_With_Underscores")), 10.0);
	TestEqual(TEXT("Cart"), Second->GetObjectField(TEXT("defaults"))->GetNumberField(TEXT("Price_With_Underscores")), 20.0);

	FIndexReviewHidden Hidden;
	FIndexReviewMixed Mixed;
	FIndexReviewUnsupported UnsupportedOnly;
	TArray<FIndexReviewMixed> Rows;
	TSet<FName> Tags;
	TMap<int32, FIndexReviewCost> Prices;
	TSubclassOf<UUserWidget> Popup;

	Describe(TEXT("Hidden"), EKind::Struct, &Hidden, false);
	Describe(TEXT("Mixed"), EKind::Struct, &Mixed, false);
	Describe(TEXT("UnsupportedOnly"), EKind::Struct, &UnsupportedOnly, false);
	Describe(TEXT("Rows"), EKind::Array, &Rows, true);
	Rows.AddDefaulted();
	Describe(TEXT("Rows"), EKind::Array, &Rows, false);
	Describe(TEXT("TagsForTest"), EKind::Set, &Tags, true);
	Prices.Add(1, Card);
	Describe(TEXT("Prices"), EKind::Map, &Prices, true);
	Describe(TEXT("Popup"), EKind::Class, &Popup, false);

	for (const TCHAR* Name : { TEXT("TestAsset"), TEXT("TestBrush"), TEXT("TestText") })
	{
		const FProperty* Property = FindFProperty<FProperty>(Owner, FName(Name));

		TestTrue(Name, Property && CanAssign(KindOf(*Property)));
	}

	const FProperty* Target = FindFProperty<FProperty>(Owner, TEXT("TargetWidget"));
	const FProperty* Bound = FindFProperty<FProperty>(Owner, TEXT("InternalLabel"));

	TestTrue(TEXT("Public widget"), Target && CanBeExposed(*Target) && KindOf(*Target) == EKind::Unsupported);
	TestTrue(TEXT("Bound widget"), Bound && !CanBeExposed(*Bound));
	auto* Unpublished = NewObject<UUserDefinedStruct>(GetTransientPackage(), NAME_None, RF_Transient);
	FStructProperty Probe(FFieldVariant(Unpublished), FName(TEXT("Unsaved")), RF_Transient);
	FJsonObject Description;
	const int32 Before = Types.Num();

	Probe.Struct = Unpublished;
	Unpublished->Status = UDSS_Dirty;
	TestFalse(TEXT("Unsaved blueprint struct rejected"), DescribeIndexField(Probe, &Card, Description, Types));
	TestEqual(TEXT("Unsaved definition not published"), Types.Num(), Before);
	return true;
}

#endif
