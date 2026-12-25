#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetIndex/ComponentMetadata.h"
#include "AssetIndex/WidgetIndex.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Assets/ResolvedResources.h"
#include "Assets/WidgetBlueprintWriter.h"
#include "AutoBlueprintLibrary.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Components/TextBlock.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Layout/LayoutValidation.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "PackageTools.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "Widgets/WidgetTreeBuilder.h"
#include "Writeback/LayoutFidelity.h"
#include "Writeback/LayoutTemplate.h"
#include "Widgets/SWidget.h"
#include "WidgetBlueprint.h"
#include "Writeback/LayoutExport.h"
#include "Writeback/LayoutWriteback.h"

namespace AutoBlueprint::InstanceTests
{
	static UWidgetBlueprint* CreateButton(const FString& Directory)
	{
		UClass* Parent = LoadClass<UUserWidget>(nullptr, TEXT("/Script/ProjectOne.InstanceAmountExample"));

		if (!Parent)
		{
			return nullptr;
		}

		UPackage* Package = CreatePackage(*(Directory / TEXT("WBP_DenomButton")));
		UWidgetBlueprint* Button = Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(
			Parent, Package, TEXT("WBP_DenomButton"), BPTYPE_Normal, UWidgetBlueprint::StaticClass(),
			UWidgetBlueprintGeneratedClass::StaticClass(), TEXT("AutoBlueprint")));

		if (!Button || !Button->WidgetTree)
		{
			return nullptr;
		}

		Button->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Button);
		Button->WidgetTree->RootWidget = Button->WidgetTree->ConstructWidget<UTextBlock>(
			UTextBlock::StaticClass(), TEXT("AmountLabel"));
		Button->WidgetTree->RootWidget->bIsVariable = true;
		Button->MarkPackageDirty();

		return CompileAndSaveWidgetBlueprint(*Button, true).bSaved ? Button : nullptr;
	}

	static bool Example(const FString& Directory, FString& Json)
	{
		FAutoBlueprintValidationResult Read;

		if (!ReadLayoutFile(TEXT("Plugins/AutoBlueprint/Examples/instance_amounts.layout.json"), Json, Read))
		{
			return false;
		}

		Json.ReplaceInline(TEXT("/Game/UI/AutoBlueprintTests/Instances/"), *Directory);
		return true;
	}

	static FString UniquePath()
	{
		return TEXT("/Game/UI/AutoBlueprintTests/P11_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT("/");
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintInstanceInputTest, "AutoBlueprint.InstanceProperties.Preflight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintInstanceInputTest::RunTest(const FString& Parameters)
{
	using namespace AutoBlueprint;

	const FString Directory = InstanceTests::UniquePath();
	UWidgetBlueprint* Button = InstanceTests::CreateButton(Directory);
	FString Json;

	if (!TestTrue(TEXT("Saved component fixture"), Button && InstanceTests::Example(Directory, Json)))
	{
		return false;
	}

	AssetIndex::FIndexRecord Entry;

	AssetIndex::SetReusable(*Button, true);

	const bool bIndexed = AssetIndex::DescribeWidget(*Button, Entry);

	AssetIndex::SetReusable(*Button, false);
	Button->GetOutermost()->SetDirtyFlag(false);

	if (!TestTrue(TEXT("Collect instance metadata"), bIndexed && Entry.Properties->HasField(TEXT("exposed_properties"))))
	{
		return false;
	}

	const auto& Fields = Entry.Properties->GetObjectField(TEXT("exposed_properties"));

	TestTrue(TEXT("Editable inherited field"), Fields->HasField(TEXT("Amount"))
		&& Fields->GetObjectField(TEXT("Amount"))->GetBoolField(TEXT("assignable")));
	TestTrue(TEXT("Only selectable enum values"), Fields->HasField(TEXT("AmountStyle"))
		&& Fields->GetObjectField(TEXT("AmountStyle"))->GetArrayField(TEXT("enum_values")).Num() == 2);
	TestTrue(TEXT("Public widget reference visible but disabled"), Fields->HasField(TEXT("TargetWidget"))
		&& !Fields->GetObjectField(TEXT("TargetWidget"))->GetBoolField(TEXT("assignable")));
	TestTrue(TEXT("Designer member generated"), FindFProperty<FObjectPropertyBase>(Button->GeneratedClass, TEXT("AmountLabel")) != nullptr);
	TestFalse(TEXT("Designer widget hidden"), Fields->HasField(TEXT("AmountLabel")));
	TestFalse(TEXT("Read-only hidden"), Fields->HasField(TEXT("ReadOnlyAmount")));

	const TCHAR* Marker = TEXT("\"Amount\": 5");
	FLayoutSpec Layout;

	const auto WidgetInput = ValidateLayoutJson(Json.Replace(Marker, TEXT("\"TargetWidget\":null")), Layout);
	TestTrue(TEXT("Public widget reference cannot be cleared explicitly"), !WidgetInput.bValid
		&& WidgetInput.Diagnostics.ContainsByPredicate([](const FAutoBlueprintDiagnostic& D)
		{
			return D.Code == TEXT("UNASSIGNABLE_INSTANCE_PROPERTY") && D.JsonPath.EndsWith(TEXT(".instance_properties.TargetWidget"));
		}));

	for (const TCHAR* Value : { TEXT("\"TransactionId\":\"-9223372036854775808\""), TEXT("\"TransactionId\":\"9223372036854775807\""),
		TEXT("\"TransactionId\":\"9007199254740993\""), TEXT("\"AmountStyle\":\"Emphasis\""),
		TEXT("\"AmountPadding\":[1,2,3,4]"), TEXT("\"AmountIcon\":null") })
	{
		TestTrue(Value, ValidateLayoutJson(Json.Replace(Marker, Value), Layout).bValid);
	}

	for (const TCHAR* Value : { TEXT("\"TransactionId\":\"9223372036854775808\""), TEXT("\"TransactionId\":123"),
		TEXT("\"TransactionId\":\"-9223372036854775809\""), TEXT("\"AmountStyle\":\"Highlighted\""),
		TEXT("\"AmountStyle\":\"Internal\""), TEXT("\"Amount\":null"), TEXT("\"Amount\":1.5"),
		TEXT("\"Amount\":2147483648"), TEXT("\"ReadOnlyAmount\":2"), TEXT("\"AmountIcon\":{\"resource\":\"missing\"}"),
		TEXT("\"ClickSounds\":null"), TEXT("\"Unknown\":3"), TEXT("\"Amount\":2,\"Amount\":3") })
	{
		const auto Check = ValidateLayoutJson(Json.Replace(Marker, Value), Layout);

		TestTrue(Value, !Check.bValid && !Check.Diagnostics.IsEmpty());
	}

	const FString Overrides =
		TEXT("\"Amount\":5,\"bAmountEnabled\":false,\"AmountScale\":0.75,\"AmountRate\":1.25,")
		TEXT("\"AmountCaption\":\"Five\",\"AmountKey\":\"Key5\",\"TransactionId\":\"9007199254740993\",")
		TEXT("\"AmountStyle\":\"Emphasis\",\"AmountPadding\":[1,2,3,4],\"AmountTint\":[0.25,0.5,1,1],")
		TEXT("\"AmountOffset\":[-2,4],\"AmountColor\":[255,0,32,255]");
	const FString Input = Json.Replace(Marker, *Overrides);
	TSharedPtr<FJsonObject> Document;
	FAutoBlueprintValidationResult Read;
	FResolvedResources Resolved;
	TStrongObjectPtr<UWidgetTree> Tree(NewObject<UWidgetTree>(GetTransientPackage(), NAME_None, RF_Transient));
	FInstanceReport Report;
	FLayoutSpec Restored;
	FString Error;

	if (!TestTrue(TEXT("Encode every scalar and aggregate"), ParseLayoutDocument(Input, Document, Read)
		&& ValidateLayoutJson(Input, Layout).bValid && PopulateLayoutTree(*Tree.Get(), Layout, Resolved, Read.Diagnostics)
		&& LayoutTemplate::ExportTree(*Document, Tree->RootWidget, Error, Report)
		&& ValidateWritebackDocument(Document, Read, Restored) && VerifyLayoutFidelity(*Tree->RootWidget, Restored, Error, Report)))
	{
		AddError(Error);
		return false;
	}

	const auto& OverridesOut = Document->GetObjectField(TEXT("root"))->GetArrayField(TEXT("children"))[1]
		->AsObject()->GetObjectField(TEXT("instance_properties"));

	TestTrue(TEXT("Int64 precision and internal enum name"), Report.Written == 13 && Report.Warnings.IsEmpty()
		&& OverridesOut->GetStringField(TEXT("TransactionId")) == TEXT("9007199254740993")
		&& OverridesOut->GetStringField(TEXT("AmountStyle")) == TEXT("Emphasis"));

	const FString Texture = Directory / TEXT("T_Preflight");
	const FString Dependencies = FString::Printf(TEXT("\"resources\":{\"tex\":{\"source_file\":\"Content/UI/Textures/T_Cashier_Basket.png\",")
		TEXT("\"package_path\":\"%s\"}},\"root\":"), *Texture);
	const FString Invalid = Json.Replace(TEXT("\"root\":"), *Dependencies)
		.Replace(Marker, TEXT("\"AmountMaterial\":{\"resource\":\"tex\"}"));
	const auto Rejected = UAutoBlueprintLibrary::GenerateFromLayout(Invalid, FAutoBlueprintBuildOptions());

	TestTrue(TEXT("Reject before importing valid PNG"), !Rejected.Widget.bSuccess && !Rejected.Widget.bAssetCreated
		&& !FPackageName::DoesPackageExist(Texture) && !FindPackage(nullptr, *Texture)
		&& Rejected.Widget.Diagnostics.ContainsByPredicate([](const FAutoBlueprintDiagnostic& D)
		{
			return D.Code == TEXT("INVALID_INSTANCE_VALUE") && D.JsonPath.EndsWith(TEXT(".instance_properties.AmountMaterial"));
		}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintInstanceRoundTripTest, "AutoBlueprint.InstanceProperties.RoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintInstanceRoundTripTest::RunTest(const FString& Parameters)
{
	using namespace AutoBlueprint;

	const FString Directory = InstanceTests::UniquePath();
	FString Json;

	if (!TestTrue(TEXT("Saved component fixture"), InstanceTests::CreateButton(Directory) && InstanceTests::Example(Directory, Json)))
	{
		return false;
	}

	const auto Built = UAutoBlueprintLibrary::GenerateFromLayout(Json, FAutoBlueprintBuildOptions()).Widget;

	if (!TestTrue(TEXT("Compile and save parent"), Built.bSuccess && Built.bSaved && Built.bCompiled))
	{
		return false;
	}

	TArray<UPackage*> Packages = {FindPackage(nullptr, *Built.CreatedPackageName)};

	if (!TestTrue(TEXT("Unload parent"), Packages[0] && UPackageTools::UnloadPackages(Packages)))
	{
		return false;
	}

	TStrongObjectPtr<UWidgetBlueprint> Page(LoadObject<UWidgetBlueprint>(nullptr, *Built.TargetAssetPath));
	UWorld* World = GEditor->GetEditorWorldContext().World();

	if (!TestTrue(TEXT("Reload parent"), Page.IsValid() && Page->WidgetTree && World))
	{
		return false;
	}

	TStrongObjectPtr<UUserWidget> Live(CreateWidget<UUserWidget>(World, TSubclassOf<UUserWidget>(Page->GeneratedClass.Get())));

	if (!TestTrue(TEXT("Instantiate"), Live.IsValid()))
	{
		return false;
	}

	const TSharedRef<SWidget> Screen = Live->TakeWidget();

	Screen->SlatePrepass(1.0f);

	for (int32 Expected : {1, 5, 10})
	{
		const FName Name(*FString::Printf(TEXT("DenomButton_%d"), Expected));
		UWidget* Template = Page->WidgetTree->FindWidget(Name);
		UUserWidget* Instance = Cast<UUserWidget>(Live->GetWidgetFromName(Name));
		const FIntProperty* Amount = Template ? FindFProperty<FIntProperty>(Template->GetClass(), TEXT("Amount")) : nullptr;
		const UTextBlock* Label = Instance ? Cast<UTextBlock>(Instance->GetWidgetFromName(TEXT("AmountLabel"))) : nullptr;

		if (!TestTrue(TEXT("Independent template, instance, label and unchanged default"), Amount && Instance && Label
			&& Amount->GetPropertyValue_InContainer(Template) == Expected && Amount->GetPropertyValue_InContainer(Instance) == Expected
			&& Amount->GetPropertyValue_InContainer(Template->GetClass()->GetDefaultObject()) == 1
			&& Label->GetText().ToString() == FText::AsNumber(Expected).ToString()))
		{
			return false;
		}
	}

	const FString Relative = TEXT("UIBlueprintLayouts/Amounts_") + FGuid::NewGuid().ToString() + TEXT(".json");
	const FString Full = FPaths::ProjectDir() / Relative;
	const FString Target = Directory / TEXT("WBP_Copy");
	FInstanceReport Report;
	FString Error;

	if (!ExportNewLayout(*Page.Get(), Relative, Target, FVector2D(440, 200), Error, &Report))
	{
		AddError(Error);
		return false;
	}

	ON_SCOPE_EXIT
	{
		IFileManager::Get().Delete(*Full);
	};

	TestTrue(TEXT("Only the two overrides"), Report.Written == 2 && Report.Warnings.IsEmpty());

	UWidget* Five = Page->WidgetTree->FindWidget(TEXT("DenomButton_5"));
	const FArrayProperty* Sounds = FindFProperty<FArrayProperty>(Five->GetClass(), TEXT("ClickSounds"));

	if (!TestNotNull(TEXT("Sound fixture"), Sounds))
	{
		return false;
	}

	FScriptArrayHelper Array(Sounds, Sounds->ContainerPtrToValuePtr<void>(Five));

	Array.AddValue();
	const FString Other = Relative.LeftChop(5) + TEXT("_partial.json");
	FInstanceReport Partial;

	if (!ExportNewLayout(*Page.Get(), Other, Directory / TEXT("WBP_Partial"), FVector2D(440, 200), Error, &Partial))
	{
		AddError(Error);
		return false;
	}

	IFileManager::Get().Delete(*(FPaths::ProjectDir() / Other));
	TestTrue(TEXT("Independent export reports partial success"), Partial.Written == 2 && Partial.Warnings.Num() == 1
		&& Partial.IsSkipped(Five->GetFName(), TEXT("ClickSounds")));

	BindLayoutSource(*Page.Get(), Relative, Target);
	Page->GetOutermost()->SetDirtyFlag(false);

	if (!OverwriteBoundLayout(*Page.Get(), Relative, Error, &Report))
	{
		AddError(Error);
		return false;
	}

	FString Updated;

	if (!TestTrue(TEXT("Warn only for the edited unsupported property"), Report.Written == 2 && Report.Warnings.Num() == 1
		&& Report.IsSkipped(Five->GetFName(), TEXT("ClickSounds")) && FFileHelper::LoadFileToString(Updated, *Full)
		&& !Updated.Contains(TEXT("ClickSounds"))))
	{
		return false;
	}

	const auto Copy = UAutoBlueprintLibrary::GenerateFromLayout(Updated, FAutoBlueprintBuildOptions()).Widget;

	TestTrue(TEXT("Export can regenerate"), Copy.bSuccess && Copy.bSaved);
	return true;
}

#endif
