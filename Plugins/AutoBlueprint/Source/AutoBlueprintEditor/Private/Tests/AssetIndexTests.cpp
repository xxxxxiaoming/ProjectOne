#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetIndex/AssetIndexActions.h"
#include "AssetIndex/WidgetIndex.h"
#include "AssetIndex/IndexTypes.h"
#include "AssetIndex/AssetIndexListener.h"
#include "Misc/CoreDelegates.h"
#include "Dom/JsonObject.h"
#include "AssetIndex/AutoBlueprintIndexSettings.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintSharedTypesTest,
	"AutoBlueprint.AssetIndex.SharedTypes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintSharedTypesTest::RunTest(const FString& Parameters)
{
	using namespace AutoBlueprint::AssetIndex;

	const FString Directory = FPaths::ProjectSavedDir() / TEXT("AutoBlueprint/Tests") / FGuid::NewGuid().ToString();
	const FString File = Directory / TEXT("AssetIndex.json");
	const FString Fixture = FPaths::ProjectPluginsDir() / TEXT("AutoBlueprint/Scripts/Tests/Fixtures/AssetIndex-v3.json");
	const FString Card = TEXT("/Game/UI/WBP_Card.WBP_Card");
	const FString Cart = TEXT("/Game/UI/WBP_CartItem.WBP_CartItem");
	const FString Money = TEXT("/Script/ProjectOne.Money");
	FSnapshot Sample;
	FString Error;

	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*Directory, false, true);
	};

	if (!TestTrue(TEXT("Read shared fixture"), ReadIndex(Fixture, Sample, Error) && Sample.Version == 3
		&& Sample.Records.Contains(Card) && Sample.Records.Contains(Cart) && Sample.Types.Num() == 2
		&& Sample.Records.FindChecked(Card).Types.Contains(Money) && Sample.Records.FindChecked(Cart).Types.Contains(Money)))
	{
		AddError(Fixture + Error);
		return false;
	}

	const FString Legacy = TEXT("{\"version\":2,\"assets\":{}}");
	FSnapshot Before;
	FSnapshot Current;

	if (!TestTrue(TEXT("Incremental save keeps v2 readable"), IFileManager::Get().MakeDirectory(*Directory, true)
		&& FFileHelper::SaveStringToFile(Legacy, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
		&& MergeSaved(File, Sample.Records, Error) && ReadIndex(File, Before, Error) && Before.Version == 2
		&& Before.Records.Num() == 2 && Before.Types.IsEmpty()))
	{
		AddError(Error);
		return false;
	}

	if (!TestTrue(TEXT("Confirmed migration publishes shared types once"),
		WriteIndex(File, Before, Sample.Records, Error, FTableWrites(), true) == EWriteResult::Success
		&& ReadIndex(File, Current, Error) && Current.Version == 3 && Current.Types.Num() == 2))
	{
		AddError(Error);
		return false;
	}

	FRecords Conflict = Sample.Records;
	Conflict.FindChecked(Card).Types.Add(Money, MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()));
	TestFalse(TEXT("Conflicting shared definitions refused"), MergeSaved(File, Conflict, Error));
	TestTrue(TEXT("Conflict preserves previous file"), Current.Matches(File));

	FRecords MissingCapability = Sample.Records;
	const auto Props = MissingCapability.FindChecked(Card).Properties;
	const auto Field = Props->GetObjectField(TEXT("exposed_properties"))->GetObjectField(TEXT("ProductInfo"));

	Field->RemoveField(TEXT("assignable"));
	TestFalse(TEXT("v3 requires explicit capabilities"), MergeSaved(File, MissingCapability, Error));
	TestTrue(TEXT("Invalid update preserves previous file"), Current.Matches(File));
	Field->SetBoolField(TEXT("assignable"), false);

	FRecords Remaining = Sample.Records;
	Remaining.Remove(Card);

	FSnapshot One;
	TestTrue(TEXT("Keep transitive types while cart references them"),
		WriteIndex(File, Current, Remaining, Error, FTableWrites(), false, true) == EWriteResult::Success
		&& ReadIndex(File, One, Error) && One.Types.Num() == 2 && One.Records.Num() == 1);

	FSnapshot Empty;
	TestTrue(TEXT("Confirmed cleanup after final reference"),
		WriteIndex(File, One, {}, Error, FTableWrites(), false, true) == EWriteResult::Success
		&& ReadIndex(File, Empty, Error) && Empty.Types.IsEmpty() && Empty.Version == 3);

	FIndexTypes Broken = Sample.Types;
	Broken.Remove(Money);
	TestFalse(TEXT("Missing nested type refused"), ValidateIndexTypes(Sample.Records, Broken, Error));
	TestTrue(TEXT("Diagnostic identifies reference"), Error.Contains(Money));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintIndexShutdownTest,
	"AutoBlueprint.AssetIndex.Shutdown", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintIndexShutdownTest::RunTest(const FString& Parameters)
{
	using namespace AutoBlueprint::AssetIndex;

	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir(), TEXT("AutoBlueprint/Tests")) / FGuid::NewGuid().ToString();
	const FString File = Directory / TEXT("AssetIndex.json");
	const FString Path = TEXT("/Game/UI/T_Shutdown.T_Shutdown");
	FAssetIndexListener Listener;

	Listener.TestIndexFile = File;

	ON_SCOPE_EXIT
	{
		Listener.Stop();
		IFileManager::Get().DeleteDirectory(*Directory, false, true);
	};

	// Exercise the local receiver only. Broadcasting the global event would stop the editor.
	Listener.Start();
	TestTrue(TEXT("Pre-exit registered"), FCoreDelegates::OnEnginePreExit.IsBoundToObject(&Listener));
	Listener.Pending.Add(Path).Size = FIntPoint(16, 32);
	Listener.TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(&Listener, &FAssetIndexListener::Tick));
	Listener.OnEnginePreExit();

	TestFalse(TEXT("Pre-exit detached"), FCoreDelegates::OnEnginePreExit.IsBoundToObject(&Listener));
	TestFalse(TEXT("Ticker detached"), Listener.TickHandle.IsValid());
	TestTrue(TEXT("Batch consumed"), Listener.Pending.IsEmpty());

	FSnapshot Snapshot;
	FString Error;

	if (!TestTrue(TEXT("Last save persisted"), ReadIndex(File, Snapshot, Error) && Snapshot.Records.Contains(Path)))
	{
		return false;
	}

	TestTrue(TEXT("Saved size"), Snapshot.Records.FindChecked(Path).Size == FIntPoint(16, 32));
	Listener.OnEnginePreExit();
	Listener.Stop();
	TestTrue(TEXT("Repeated shutdown leaves file intact"), Snapshot.Matches(File));

	Listener.Start();
	Listener.Pending.Add(Path).Size = FIntPoint(64, 64);
	Listener.Stop();
	Listener.Stop();
	TestTrue(TEXT("Late cleanup discards unsafe batch"), Listener.Pending.IsEmpty());
	TestTrue(TEXT("Late cleanup never writes"), Snapshot.Matches(File));
	TestFalse(TEXT("Fallback detached"), FCoreDelegates::OnEnginePreExit.IsBoundToObject(&Listener));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintIndexScopeTest,
	"AutoBlueprint.AssetIndex.Scope", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintIndexScopeTest::RunTest(const FString& Parameters)
{
	AutoBlueprint::AssetIndex::FScope Scope;

	Scope.Include = { TEXT("/Game/UI"), TEXT("/Game/Shared/") };
	Scope.Exclude = { TEXT("/Game/UI/Private") };

	TestTrue(TEXT("Normalize project settings"), Scope.Normalize());
	TestTrue(TEXT("Shared directory"), Scope.Contains(TEXT("/Game/Shared/Icons/T.T")));
	TestFalse(TEXT("Directory segment boundary"), Scope.Contains(TEXT("/Game/UIBackup/T.T")));
	TestFalse(TEXT("Exclusions win"), Scope.Contains(TEXT("/Game/UI/Private/Icons/T.T")));
	TestTrue(TEXT("P7 sample retained"), Scope.Contains(TEXT("/Game/UI/AutoBlueprintTests/P7Cashier/Textures/T.T")));
	TestTrue(TEXT("P9 sample retained"), Scope.Contains(TEXT("/Game/UI/AutoBlueprintTests/P9/T.T")));

	const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);

	for (const TCHAR* Phase : { TEXT("P4_"), TEXT("P5_"), TEXT("P6_") })
	{
		const FString Path = FString(TEXT("/Game/UI/AutoBlueprintTests/")) + Phase + Id + TEXT("/T.T");

		TestFalse(TEXT("Generated automation fixture excluded"), Scope.Contains(Path));
	}

	AutoBlueprint::AssetIndex::FScope Modified = Scope;

	Modified.Include.Add(TEXT("/Game/UI/Sub/"));
	TestFalse(TEXT("Redundant entry does not expand effective scope"), Modified.Expands(Scope));

	Modified.Exclude.Reset();
	TestTrue(TEXT("Removing an exclusion restores a subtree"), Modified.Expands(Scope));
	TestFalse(TEXT("A pure reduction is not an expansion"), Scope.Expands(Modified));

	Modified.Include = { TEXT("/Game/Other/") };
	TestTrue(TEXT("A replacement can shrink and expand simultaneously"), Modified.Expands(Scope));

	const FString Fixture = TEXT("/Game/UI/AutoBlueprintTests/WBP_User_") + Id + TEXT("_Copy");

	TestFalse(TEXT("Temporary layout export excluded"), Scope.Contains(Fixture + TEXT(".") + FPaths::GetCleanFilename(Fixture)));

	Scope.Include = { TEXT("/Engine/UI/") };
	TestFalse(TEXT("Project only"), Scope.Normalize());

	Scope.Include = { TEXT("/Game/UI/../Other/") };
	TestFalse(TEXT("Traversal refused"), Scope.Normalize());

	Scope.Include.Reset();
	TestFalse(TEXT("Empty whitelist refused"), Scope.Normalize());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintIndexStoreTest,
	"AutoBlueprint.AssetIndex.StoreAndRebuild", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintIndexStoreTest::RunTest(const FString& Parameters)
{
	using namespace AutoBlueprint::AssetIndex;

	IFileManager& Files = IFileManager::Get();
	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir(), TEXT("AutoBlueprint/Tests")) / FGuid::NewGuid().ToString();
	const FString File = Directory / TEXT("AssetIndex.json");
	const FString A = TEXT("/Game/UI/A/T_Button.T_Button");
	const FString B = TEXT("/Game/UI/B/T_Button.T_Button");
	FString Error;
	FSnapshot Empty;
	FSnapshot First;
	FRecords Saved;

	ON_SCOPE_EXIT
	{
		Files.DeleteDirectory(*Directory, false, true);
	};

	TestTrue(TEXT("Preview without creating directory"), ReadIndex(File, Empty, Error) && !Files.DirectoryExists(*Directory));

	FIndexRecord& Item = Saved.Add(B);

	Item.SourceFile = TEXT("Content/UI/Textures/按钮.png");
	Item.SourceHash = TEXT("aabbccddeeff00112233445566778899");
	Item.bKnownImport = true;
	Item.Size = FIntPoint(20, 10);

	if (!TestTrue(TEXT("Save and reload"), MergeSaved(File, Saved, Error) && ReadIndex(File, First, Error) && First.Records.Contains(B)))
	{
		AddError(Error);
		return false;
	}

	TestTrue(TEXT("Concurrent first creation refused"), WriteIndex(File, Empty, {}, Error) == EWriteResult::Changed);
	FRecords Unknown;

	Unknown.Add(B);
	TestTrue(TEXT("No source data does not erase history"), MergeSaved(File, Unknown, Error) && First.Matches(File));

	Saved.Reset();
	Saved.Add(A).Size = FIntPoint(4, 8);

	FSnapshot Both;

	if (!TestTrue(TEXT("Merge same-name textures"), MergeSaved(File, Saved, Error) && ReadIndex(File, Both, Error)
		&& Both.Records.Contains(A) && Both.Records.Contains(B)))
	{
		AddError(Error);
		return false;
	}

	TestTrue(TEXT("Stale preview refused"), WriteIndex(File, First, First.Records, Error) == EWriteResult::Changed && Both.Matches(File));
	TestTrue(TEXT("No byte changes on repeat"), MergeSaved(File, Saved, Error) && Both.Matches(File));

	FRebuildPreview Review;

	Review.Build(Both.Records, {});
	TestTrue(TEXT("Empty registry keeps both records"), Review.Updated.Num() == 2 && Review.Changed.IsEmpty());

	FRecords Scan;

	Scan.Add(B).Size = FIntPoint(21, 10);
	Scan.Add(TEXT("/Game/UI/C/T.T"));
	Review.Build(Both.Records, Scan);

	TestTrue(TEXT("Preview counts and field values"), Review.Added.Num() == 1 && Review.Changed.Num() == 1
		&& Review.Changed[0].Contains(TEXT("width")) && Review.Changed[0].Contains(TEXT("20 → 21")));
	TestTrue(TEXT("Missing source retains imported MD5"), Review.Updated.FindChecked(B).SourceHash == First.Records.FindChecked(B).SourceHash);

	Scan.FindChecked(B).bKnownImport = true;
	Scan.FindChecked(B).SourceFile = TEXT("Content/UI/Textures/New.png");
	Review.Build(Both.Records, Scan);

	TestTrue(TEXT("New import never inherits old hash"), Review.Updated.FindChecked(B).SourceHash.IsEmpty());
	TestTrue(TEXT("Preview leaves bytes untouched"), Both.Matches(File));

#if PLATFORM_WINDOWS
	if (FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*File, true))
	{
		TestTrue(TEXT("Read-only refuses replacement"), WriteIndex(File, Both, Review.Updated, Error) == EWriteResult::Failed);
		FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*File, false);
		TestTrue(TEXT("Read-only preserved original"), Both.Matches(File));
	}
#endif

	const FString Widget = TEXT("/Game/UI/Components/WBP_Key.WBP_Key");
	FRecords Widgets;
	FIndexRecord& Entry = Widgets.Add(Widget);
	const auto Fields = MakeShared<FJsonObject>();
	const auto Caption = MakeShared<FJsonObject>();
	FSnapshot Mixed;

	Caption->SetStringField(TEXT("type"), TEXT("FText"));
	Caption->SetBoolField(TEXT("assignable"), true);
	Caption->SetStringField(TEXT("declaring_class"), Widget + TEXT("_C"));
	Fields->SetObjectField(TEXT("CaptionText"), Caption);

	Entry.bReusable = true;
	Entry.Type = TEXT("WidgetBlueprint");
	Entry.Properties = MakeShared<FJsonObject>();
	Entry.Properties->SetStringField(TEXT("class_path"), Widget + TEXT("_C"));
	Entry.Properties->SetStringField(TEXT("preview_file"), PreviewPath(Widget));
	Entry.Properties->SetArrayField(TEXT("tags"), { MakeShared<FJsonValueString>(TEXT("Confirm")) });
	Entry.Properties->SetObjectField(TEXT("exposed_properties"), Fields);

	if (!TestTrue(TEXT("Round-trip mixed assets"), MergeSaved(File, Widgets, Error) && ReadIndex(File, Mixed, Error)
		&& Mixed.Records.Num() == 3 && Mixed.Records.Contains(Widget) && Mixed.Records.FindChecked(Widget).bReusable))
	{
		AddError(Error);
		return false;
	}

	TestTrue(TEXT("Nested properties stable"), MergeSaved(File, Widgets, Error) && Mixed.Matches(File));
	Entry.Properties->SetStringField(TEXT("preview_file"), TEXT("Other.png"));
	TestFalse(TEXT("Preview must belong to asset"), ValidWidgetProperties(Widget, Entry));
	Entry.Properties->RemoveField(TEXT("preview_file"));
	Entry.bReusable = false;
	Review.Build(Mixed.Records, Widgets);
	TestTrue(TEXT("Unmark shown in preview"), Review.Changed.Num() == 1 && Review.Changed[0].Contains(TEXT("is_reusable")));

	for (const TCHAR* Invalid : { TEXT("{"), TEXT("{\"version\":3,\"assets\":{}}"),
		TEXT("{\"version\":1,\"assets\":{},\"assets\":{}}"),
		TEXT("{\"version\":1,\"assets\":{\"/Game/T.T\":{\"name\":\"T\",\"object_path\":\"/Game/X.X\",\"type\":\"Texture2D\",\"properties\":{}}}}") })
	{
		FString Unchanged;

		TestTrue(TEXT("Write invalid test input"), FFileHelper::SaveStringToFile(Invalid, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
		TestFalse(TEXT("Incompatible file blocks update"), MergeSaved(File, Saved, Error));
		TestTrue(TEXT("Original retained"), FFileHelper::LoadFileToString(Unchanged, *File) && Unchanged == Invalid);
	}

	TArray<FString> Remnants;

	Files.FindFiles(Remnants, *(Directory / TEXT("*.tmp")), true, false);
	TestTrue(TEXT("Temporary files removed"), Remnants.IsEmpty());

	return true;
}

#endif
