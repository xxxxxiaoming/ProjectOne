#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetIndex/AssetIndexActions.h"
#include "AssetIndex/IndexTypes.h"
#include "Engine/UserDefinedStruct.h"
#include "HAL/FileManager.h"
#include "Misc/ScopeExit.h"
#include "Styling/StyleColors.h"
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

	const FString Temp = FPaths::ProjectSavedDir() / TEXT("AutoBlueprint/Tests") / FGuid::NewGuid().ToString();
	const FString File = Temp / TEXT("AssetIndex.json");
	TSharedPtr<FJsonObject> Root;

	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*Temp, false, true);
	};

	if (!IFileManager::Get().MakeDirectory(*Temp, true)
		|| !FFileHelper::LoadFileToString(Text, *(Directory / TEXT("AssetIndex-v3.json")))
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root))
	{
		AddError(TEXT("Cannot prepare disk read fixture"));
		return false;
	}

	const auto DiskFields = Root->GetObjectField(TEXT("assets"))->GetObjectField(Card)
		->GetObjectField(TEXT("properties"))->GetObjectField(TEXT("exposed_properties"));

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

		if (Name.StartsWith(TEXT("Brush ")) || Name == TEXT("table"))
		{
			FString Json;
			FSnapshot Snapshot;
			TArray<uint8> Before;
			TArray<uint8> After;

			DiskFields->SetObjectField(TEXT("Probe"), Case->GetObjectField(TEXT("field")));
			Error.Reset();

			TestTrue(Name, FJsonSerializer::Serialize(Root.ToSharedRef(), TJsonWriterFactory<>::Create(&Json))
				&& FFileHelper::SaveStringToFile(Json, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
				&& FFileHelper::LoadFileToArray(Before, *File) && !ReadIndex(File, Snapshot, Error)
				&& Error.Contains(Card + TEXT(".Probe.defaults[0]")) && !MergeSaved(File, Sample.Records, Error)
				&& FFileHelper::LoadFileToArray(After, *File) && Before == After);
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintIndexBrushTest,
	"AutoBlueprint.AssetIndex.BrushDefaults", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintIndexBrushTest::RunTest(const FString& Parameters)
{
	using namespace AutoBlueprint::AssetIndex;

	const FString Directory = FPaths::ProjectSavedDir() / TEXT("AutoBlueprint/Tests") / FGuid::NewGuid().ToString();
	const FString File = Directory / TEXT("AssetIndex.json");
	const FString Fixture = FPaths::ProjectPluginsDir() / TEXT("AutoBlueprint/Scripts/Tests/Fixtures/AssetIndex-v3.json");
	const FString Card = TEXT("/Game/UI/WBP_Card.WBP_Card");
	const FString Cart = TEXT("/Game/UI/WBP_CartItem.WBP_CartItem");
	FSnapshot Batch;
	FString Error;

	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*Directory, false, true);
	};

	if (!IFileManager::Get().MakeDirectory(*Directory, true) || !ReadIndex(Fixture, Batch, Error)
		|| !Batch.Records.Contains(Card) || !Batch.Records.Contains(Cart) || !MergeSaved(File, Batch.Records, Error))
	{
		AddError(Fixture + Error);
		return false;
	}

	auto& Record = Batch.Records.FindChecked(Card);
	const auto Fields = Record.Properties->GetObjectField(TEXT("exposed_properties"));
	const UClass* Owner = UIndexReviewWidget::StaticClass();
	auto Capture = [&](const TCHAR* Name, const void* Address, bool bExpected)
	{
		const FProperty* Property = FindFProperty<FProperty>(Owner, Name);
		auto Field = MakeShared<FJsonObject>();

		if (Property && DescribeIndexField(*Property, Address, *Field, Record.Types, Card))
		{
			Field->SetStringField(TEXT("declaring_class"), Owner->GetPathName());
			Fields->SetObjectField(Name, Field);
			TestEqual(Name, Field->HasField(TEXT("defaults")), bExpected);
			TestFalse(Name, Field->GetBoolField(TEXT("assignable")));
		}
		else
		{
			AddError(FString(TEXT("Missing description for ")) + Name);
		}

		return Field;
	};

	FSlateBrush Good;
	TArray<FSlateBrush> Styles;

	Good.Margin = FMargin(0.25f);
	Good.TintColor = FSlateColor::UseForeground();
	Good.OutlineSettings.Color = FSlateColor(FLinearColor(2, 0, 0, 1));

	const auto Empty = Capture(TEXT("ButtonStyles"), &Styles, true);

	TestTrue(TEXT("Empty array stays empty"), Empty->GetArrayField(TEXT("defaults")).IsEmpty());
	Styles.Add(Good);

	const auto Valid = Capture(TEXT("ButtonStyles"), &Styles, true);

	TestEqual(TEXT("Legal array retains its brush"), Valid->GetArrayField(TEXT("defaults")).Num(), 1);

	Styles[0].ImageSize.X = -1;
	Capture(TEXT("ButtonStyles"), &Styles, false);
	Styles[0] = Good;
	Styles[0].OutlineSettings.Width = -1;
	Capture(TEXT("ButtonStyles"), &Styles, false);
	Styles[0] = Good;
	Styles[0].OutlineSettings.CornerRadii.Y = -1;
	Capture(TEXT("ButtonStyles"), &Styles, false);
	Styles[0] = Good;
	Styles[0].TintColor = FSlateColor(EStyleColor::Panel);
	Capture(TEXT("ButtonStyles"), &Styles, false);

	FSlateBrush Invalid = Good;

	Invalid.Margin.Left = 2;
	Styles[0] = Invalid;
	Capture(TEXT("ButtonStyles"), &Styles, false);
	Styles.Insert(Good, 0);
	Capture(TEXT("ButtonStyles"), &Styles, false);
	TestEqual(TEXT("Source margin unchanged"), Styles[1].Margin.Left, 2.0f);

	FIndexReviewStyle Style;
	TMap<int32, FSlateBrush> ById;

	Style.Brush = Good;
	Capture(TEXT("StyleForTest"), &Style, true);
	Style.Brush = Invalid;
	ById.Add(1, Invalid);
	Capture(TEXT("StyleForTest"), &Style, false);
	Capture(TEXT("StylesById"), &ById, false);

	TArray<FIndexReviewStyle> Nested = { Style };

	Capture(TEXT("StyleRows"), &Nested, false);
	ById.Add(1, Good);
	Capture(TEXT("StylesById"), &ById, true);

	// Update a second existing asset in the very same merge.
	const auto CartFields = Batch.Records.FindChecked(Cart).Properties->GetObjectField(TEXT("exposed_properties"));

	CartFields->GetObjectField(TEXT("ItemInfo"))->GetObjectField(TEXT("defaults"))->SetNumberField(TEXT("Stock"), 37);

	FSnapshot Saved;

	if (!MergeSaved(File, Batch.Records, Error) || !ReadIndex(File, Saved, Error)
		|| !Saved.Records.Contains(Card) || !Saved.Records.Contains(Cart))
	{
		AddError(File + Error);
		return false;
	}

	const auto Updated = Saved.Records.FindChecked(Card).Properties->GetObjectField(TEXT("exposed_properties"));
	const auto Array = Updated->GetObjectField(TEXT("ButtonStyles"));
	const auto Element = Array->GetObjectField(TEXT("element"));
	const auto Other = Saved.Records.FindChecked(Cart).Properties->GetObjectField(TEXT("exposed_properties"));

	TestTrue(TEXT("Description survives without partial defaults"), !Array->HasField(TEXT("defaults"))
		&& Array->GetStringField(TEXT("kind")) == TEXT("array") && !Array->GetBoolField(TEXT("assignable"))
		&& Element->GetStringField(TEXT("type")) == TEXT("FSlateBrush") && Element->GetBoolField(TEXT("assignable")));
	TestTrue(TEXT("Other defaults survive"), Updated->GetObjectField(TEXT("StylesById"))->GetArrayField(TEXT("defaults")).Num() == 1);
	TestEqual(TEXT("Other widget updated"), Other->GetObjectField(TEXT("ItemInfo"))->GetObjectField(TEXT("defaults"))
		->GetNumberField(TEXT("Stock")), 37.0);
	return true;
}

#endif
