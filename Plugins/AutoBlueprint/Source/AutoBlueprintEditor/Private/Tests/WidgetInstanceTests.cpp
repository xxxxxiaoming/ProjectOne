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
#include "Components/Button.h"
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
#include "Widgets/AppearanceValues.h"
#include "Styling/StyleColors.h"
#include "Writeback/WidgetAppearance.h"
#include "UObject/TextProperty.h"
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

	TestTrue(TEXT("Array element described without enabling assignment"), Fields->HasField(TEXT("ClickSounds"))
		&& Fields->GetObjectField(TEXT("ClickSounds"))->GetStringField(TEXT("kind")) == TEXT("array")
		&& Fields->GetObjectField(TEXT("ClickSounds"))->HasTypedField<EJson::Object>(TEXT("element"))
		&& !Fields->GetObjectField(TEXT("ClickSounds"))->GetBoolField(TEXT("assignable")));
	TestTrue(TEXT("Appearance fields assignable"), Fields->HasField(TEXT("AmountTitle")) && Fields->HasField(TEXT("AmountBrush"))
		&& Fields->GetObjectField(TEXT("AmountTitle"))->GetBoolField(TEXT("assignable"))
		&& Fields->GetObjectField(TEXT("AmountBrush"))->GetBoolField(TEXT("assignable")));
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintAppearanceTest, "AutoBlueprint.InstanceProperties.Appearance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintAppearanceTest::RunTest(const FString& Parameters)
{
	using namespace AutoBlueprint;

	const FString Directory = InstanceTests::UniquePath();
	FString Json;

	if (!TestTrue(TEXT("Saved appearance component"), InstanceTests::CreateButton(Directory) && InstanceTests::Example(Directory, Json)))
	{
		return false;
	}

	const TCHAR* Marker = TEXT("\"Amount\": 5");
	const TCHAR* Values = TEXT(R"json("AmountTitle":{"namespace":"Shop","key":"Buy","source":"Confirm"},
		"AmountBrush":{"draw_as":"RoundedBox","image_size":[200,80],"tiling":"Both","mirroring":"Horizontal",
		"margin":[0.25,0,0,0],"tint":"Foreground","outline_settings":{"corner_radii":[1,2,3,4],
		"color":{"specified":[2,0,0,1]},"width":3,"rounding_type":"FixedRadius","use_brush_transparency":true}})json");
	const FString Input = Json.Replace(Marker, Values);
	FLayoutSpec Layout;

	for (const TCHAR* Invalid : {TEXT("\"AmountTitle\":{\"resource\":null}"), TEXT("\"AmountBrush\":\"text\""),
		TEXT("\"AmountBrush\":{\"tint\":{\"color_table\":\"InvalidColorName\"}}"),
		TEXT("\"AmountTitle\":{\"string_table\":\"missing\",\"key\":\"Buy\"}")})
	{
		TestFalse(Invalid, ValidateLayoutJson(Json.Replace(Marker, Invalid), Layout).bValid);
	}

	const FString TableInput = Json.Replace(Marker, TEXT(R"json("AmountBrush":{"tint":{"color_table":"Panel"}})json"));
	const auto TableCheck = ValidateLayoutJson(TableInput, Layout);

	TestTrue(TEXT("Reject valid table name on component"), !TableCheck.bValid && !TableCheck.Diagnostics.IsEmpty()
		&& TableCheck.Diagnostics[0].Code == TEXT("UNSUPPORTED_COLOR_TABLE"));

	const FText First = FText::ChangeKey(TEXT("Shop"), TEXT("Buy"), FText::FromString(TEXT("Confirm")));
	const FText Second = FText::ChangeKey(TEXT("Shop"), TEXT("Accept"), FText::FromString(TEXT("Confirm")));

	TestFalse(TEXT("Same source with different keys"), Appearance::SameText(First, Second));

	const auto Built = UAutoBlueprintLibrary::GenerateFromLayout(Input, FAutoBlueprintBuildOptions()).Widget;

	if (!TestTrue(TEXT("Save appearance"), Built.bSuccess && Built.bSaved))
	{
		return false;
	}

	TArray<UPackage*> Packages = {FindPackage(nullptr, *Built.CreatedPackageName)};

	if (!TestTrue(TEXT("Unload appearance"), Packages[0] && UPackageTools::UnloadPackages(Packages)))
	{
		return false;
	}

	TStrongObjectPtr<UWidgetBlueprint> Page(LoadObject<UWidgetBlueprint>(nullptr, *Built.TargetAssetPath));
	UWidget* Button = Page.IsValid() && Page->WidgetTree ? Page->WidgetTree->FindWidget(TEXT("DenomButton_5")) : nullptr;
	const FStructProperty* BrushField = Button ? FindFProperty<FStructProperty>(Button->GetClass(), TEXT("AmountBrush")) : nullptr;
	const FTextProperty* TitleField = Button ? FindFProperty<FTextProperty>(Button->GetClass(), TEXT("AmountTitle")) : nullptr;

	if (!TestTrue(TEXT("Reload appearance fields"), BrushField && TitleField))
	{
		return false;
	}

	const FSlateBrush& Brush = *BrushField->ContainerPtrToValuePtr<FSlateBrush>(Button);

	TestTrue(TEXT("Serialized title identity"), Appearance::SameText(*TitleField->ContainerPtrToValuePtr<FText>(Button), First));
	TestTrue(TEXT("Serialized brush"), Brush.ImageSize.X == 200 && Brush.ImageSize.Y == 80
		&& Brush.DrawAs == ESlateBrushDrawType::RoundedBox && Brush.Tiling == ESlateBrushTileType::Both
		&& Brush.Mirroring == ESlateBrushMirrorType::Horizontal && Brush.Margin.Left == 0.25f
		&& Brush.TintColor == FSlateColor::UseForeground() && Brush.OutlineSettings.CornerRadii.W == 4
		&& Brush.OutlineSettings.Color.GetSpecifiedColor().R == 2 && Brush.OutlineSettings.Width == 3
		&& Brush.OutlineSettings.RoundingType == ESlateBrushRoundingType::FixedRadius && Brush.OutlineSettings.bUseBrushTransparency);

	TSharedPtr<FJsonObject> Document;
	FAutoBlueprintValidationResult Read;
	FInstanceReport Report;
	FString Error;

	if (!TestTrue(TEXT("Export and reconstruct appearance"), ParseLayoutDocument(Input, Document, Read)
		&& LayoutTemplate::ExportTree(*Document, Page->WidgetTree->RootWidget, Error, Report)
		&& ValidateWritebackDocument(Document, Read, Layout)
		&& VerifyLayoutFidelity(*Page->WidgetTree->RootWidget, Layout, Error, Report)))
	{
		AddError(Error);
		return false;
	}

	FResolvedResources Empty;
	FSlateBrush* Live = BrushField->ContainerPtrToValuePtr<FSlateBrush>(Button);
	const FSlateBrush Backup = *Live;

	Live->OutlineSettings.Color = FSlateColor(EStyleColor::Panel);
	TestFalse(TEXT("A component table fails the whole layout"), LayoutTemplate::ExportTree(*Document, Page->WidgetTree->RootWidget, Error, Report));
	TestTrue(TEXT("Component diagnostic"), Error.Contains(TEXT("AmountBrush.outline_settings.color")) && Error.Contains(TEXT("UNSUPPORTED_COLOR_TABLE")));
	*Live = Backup;
	Error.Reset();

	const FString Patch = Json.Replace(Marker, TEXT(R"json("AmountBrush":{"resource":null,"outline_settings":{"width":5}})json"));

	if (!TestTrue(TEXT("Validate partial override"), ValidateLayoutJson(Patch.Replace(TEXT("WBP_Amounts"), TEXT("WBP_Patch")), Layout).bValid))
	{
		return false;
	}

	const auto& Value = *Layout.Root.Children[1].InstanceProperties.Fields.FindChecked(TEXT("AmountBrush"));
	const FSlateBrush Changed = Appearance::ReadBrush(Value, Empty, Brush, true);
	LayoutTemplate::FResourceReferences References;
	const auto Difference = Appearance::WriteBrush(Changed, &Brush, References);

	TestTrue(TEXT("Recursive difference preserves size and corners"), Changed.ImageSize.X == 200 && Changed.ImageSize.Y == 80
		&& Changed.OutlineSettings.CornerRadii.W == 4 && Changed.OutlineSettings.Width == 5
		&& Difference && Difference->AsObject()->Values.Num() == 1
		&& Difference->AsObject()->GetObjectField(TEXT("outline_settings"))->Values.Num() == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintBrushFieldsTest, "AutoBlueprint.InstanceProperties.BrushFields",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintBrushFieldsTest::RunTest(const FString& Parameters)
{
	const auto CheckFields = [this](const UScriptStruct* Struct, const TSet<FName>& Expected)
	{
		TSet<FName> Seen;

		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_Edit) && !It->HasAnyPropertyFlags(CPF_Deprecated | CPF_Transient | CPF_EditConst))
			{
				TestTrue(*It->GetName(), Expected.Contains(It->GetFName()));
				Seen.Add(It->GetFName());
			}
		}

		TestEqual(*Struct->GetName(), Seen.Num(), Expected.Num());
	};

	CheckFields(FSlateBrush::StaticStruct(), {TEXT("DrawAs"), TEXT("Tiling"), TEXT("Mirroring"), TEXT("ImageSize"),
		TEXT("Margin"), TEXT("TintColor"), TEXT("OutlineSettings"), TEXT("ResourceObject")});
	CheckFields(FSlateBrushOutlineSettings::StaticStruct(), {TEXT("CornerRadii"), TEXT("Color"), TEXT("Width"),
		TEXT("RoundingType"), TEXT("bUseBrushTransparency")});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintNativeAppearanceTest, "AutoBlueprint.InstanceProperties.NativeAppearance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintNativeAppearanceTest::RunTest(const FString& Parameters)
{
	using namespace AutoBlueprint;

	const FString Target = InstanceTests::UniquePath() / TEXT("WBP_Native");
	const FString Json = FString::Printf(TEXT(R"json({
		"schema_version":1,"asset":{"package_path":"%s"},"design":{"width":640,"height":480},
		"root":{"name":"Action","type":"Button","is_variable":false,"properties":{"style":{
			"normal":{"draw_as":"Box","margin":[0.1,0.1,0.1,0.1],"tint":[1,1,1,1]},
			"hovered":{"draw_as":"Border","tint":"SubduedForeground","mirroring":"Both"},
			"pressed":{"draw_as":"RoundedBox","outline_settings":{"width":1,"color":"UseStyle"}},
			"disabled":{"draw_as":"NoDrawType","tint":"Foreground"}}},
			"children":[{"type":"TextBlock","name":"Label","is_variable":false,"slot":{"type":"Button"},
			"properties":{"text":{"namespace":"Shop","key":"Apply","source":"Apply"}}}]}})json"), *Target);
	FLayoutSpec Layout;
	FLayoutSpec Restored;
	FResolvedResources Empty;
	TStrongObjectPtr<UWidgetTree> Tree(NewObject<UWidgetTree>(GetTransientPackage(), NAME_None, RF_Transient));
	TSharedPtr<FJsonObject> Document;
	FAutoBlueprintValidationResult Read;
	FInstanceReport Report;
	FString Error;

	if (!TestTrue(TEXT("Round trip all button states and native localized label"), ParseLayoutDocument(Json, Document, Read)
		&& ValidateLayoutJson(Json, Layout).bValid && PopulateLayoutTree(*Tree.Get(), Layout, Empty, Read.Diagnostics)
		&& LayoutTemplate::ExportTree(*Document, Tree->RootWidget, Error, Report)
		&& ValidateWritebackDocument(Document, Read, Restored) && VerifyLayoutFidelity(*Tree->RootWidget, Restored, Error, Report)))
	{
		AddError(Error);
		return false;
	}

	const auto Root = Document->GetObjectField(TEXT("root"));
	const auto Style = Root->GetObjectField(TEXT("properties"))->GetObjectField(TEXT("style"));
	const auto Label = Root->GetArrayField(TEXT("children"))[0]->AsObject()->GetObjectField(TEXT("properties"))->GetObjectField(TEXT("text"));

	TestTrue(TEXT("Foreground survives"), Style->GetObjectField(TEXT("disabled"))->GetStringField(TEXT("tint")) == TEXT("Foreground"));

	for (const TCHAR* Entry : {TEXT("Panel"), TEXT("InvalidName")})
	{
		FLayoutSpec Invalid;
		const FString Table = FString::Printf(TEXT("{\"color_table\":\"%s\"}"), Entry);
		const auto Check = ValidateLayoutJson(Json.Replace(TEXT("\"Foreground\""), *Table), Invalid);

		TestTrue(TEXT("Reject explicit table before generation"), !Check.bValid && !Check.Diagnostics.IsEmpty()
			&& Check.Diagnostics[0].Code == TEXT("UNSUPPORTED_COLOR_TABLE") && Check.Diagnostics[0].WidgetName == TEXT("Action"));
	}

	TestTrue(TEXT("Source and key survive"), Label->GetStringField(TEXT("key")) == TEXT("Apply")
		&& Label->GetStringField(TEXT("source")) == TEXT("Apply") && Label->GetStringField(TEXT("namespace")) == TEXT("Shop"));

	// Force different inactive channels on a transient button. Do not depend
	// on the allocator or theme producing the original QA failure by chance.
	const FStructProperty* Raw = FindFProperty<FStructProperty>(FSlateColor::StaticStruct(), TEXT("SpecifiedColor"));
	UButton* Action = Cast<UButton>(Tree->RootWidget);

	if (!TestTrue(TEXT("Reflected inactive channel on test button"), Action && Raw && Raw->Struct == TBaseStructure<FLinearColor>::Get()))
	{
		return false;
	}

	const FButtonStyle OriginalStyle = Action->GetStyle();
	FButtonStyle Edited = OriginalStyle;
	const FLinearColor Sentinel(0.125f, 0.25f, 0.5f, 0.75f);

	*Raw->ContainerPtrToValuePtr<FLinearColor>(&Edited.Disabled.TintColor) = Sentinel;
	Action->SetStyle(Edited);

	LayoutTemplate::FResourceReferences References;
	const auto Encoded = Appearance::WriteBrush(Action->GetStyle().Disabled, nullptr, References);

	TestTrue(TEXT("Inactive channels cannot flatten Foreground"), Encoded && Encoded->AsObject()->GetStringField(TEXT("tint")) == TEXT("Foreground"));

	const FButtonStyle& AfterComparison = Action->GetStyle();

	TestTrue(TEXT("Comparison leaves source storage unchanged"),
		*Raw->ContainerPtrToValuePtr<FLinearColor>(&AfterComparison.Disabled.TintColor) == Sentinel);

	Edited = OriginalStyle;
	Action->SetStyle(Edited);
	TestTrue(TEXT("Unmodified style still matches"), VerifyLayoutFidelity(*Action, Restored, Error, Report));

	FButtonStyle ChangedPadding = Edited;

	ChangedPadding.NormalPadding.Left += 1.0f;
	Action->SetStyle(ChangedPadding);
	TestFalse(TEXT("Unrelated button style difference still blocks fidelity"), VerifyLayoutFidelity(*Action, Restored, Error, Report));
	Action->SetStyle(Edited);
	Error.Reset();

	Edited.Disabled.TintColor = FSlateColor(EStyleColor::Panel);
	Action->SetStyle(Edited);
	TestFalse(TEXT("Explicit table blocks entire tree"), LayoutTemplate::ExportTree(*Document, Tree->RootWidget, Error, Report));
	TestTrue(TEXT("Identifies unsupported field"), Error.Contains(TEXT("UNSUPPORTED_COLOR_TABLE")) && Error.Contains(TEXT("disabled.tint")));
	Error.Reset();
	TestFalse(TEXT("Disabled table cannot replace Foreground"),
		VerifyLayoutFidelity(*Tree->RootWidget, Restored, Error, Report));
	TestTrue(TEXT("Fidelity identifies the button style"), Error.Contains(TEXT("WidgetStyle")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintBrushColorIdentityTest, "AutoBlueprint.InstanceProperties.BrushColorIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintBrushColorIdentityTest::RunTest(const FString& Parameters)
{
	using namespace AutoBlueprint;

	const FSlateColor Panel(EStyleColor::Panel);
	const FSlateColor Fixed(Panel.GetSpecifiedColor());
	FSlateBrush Reference;

	Reference.TintColor = Panel;
	Reference.OutlineSettings.Color = Panel;

	FSlateBrush Identical = Reference;
	FSlateBrush FixedTint = Reference;
	FSlateBrush FixedOutline = Reference;
	FSlateBrush OtherEntry = Reference;

	Identical.TintColor = FSlateColor(EStyleColor::Panel);
	FixedTint.TintColor = Fixed;
	FixedOutline.OutlineSettings.Color = Fixed;
	OtherEntry.TintColor = FSlateColor(EStyleColor::Background);

	TestTrue(TEXT("Fresh Panel references compare equal"), Appearance::SameBrush(Reference, Identical));
	TestTrue(TEXT("Same displayed RGBA"), Panel.GetSpecifiedColor() == Fixed.GetSpecifiedColor());
	TestFalse(TEXT("Panel is not a literal background color"), Appearance::IsFixedColor(Panel));
	TestTrue(TEXT("Literal color remains eligible for background_color"), Appearance::IsFixedColor(Fixed));
	TestFalse(TEXT("Fixed tint loses Panel identity"), Appearance::SameBrush(Reference, FixedTint));
	TestFalse(TEXT("Fixed outline loses Panel identity"), Appearance::SameBrush(Reference, FixedOutline));
	TestFalse(TEXT("Different table entries remain distinct"), Appearance::SameBrush(Reference, OtherEntry));

	LayoutTemplate::FResourceReferences References;
	const auto Unchanged = Appearance::WriteBrush(Reference, &Identical, References);
	const auto Tint = Appearance::WriteBrush(Reference, &FixedTint, References);
	const auto Outline = Appearance::WriteBrush(Reference, &FixedOutline, References);
	const auto Other = Appearance::WriteBrush(OtherEntry, &Reference, References);
	const auto Literal = Appearance::WriteBrush(FixedTint, &Reference, References);

	TestTrue(TEXT("Same reference produces no delta"), Unchanged && Unchanged->AsObject()->Values.IsEmpty());
	TestFalse(TEXT("Reject explicit tint"), Tint.IsValid());
	TestFalse(TEXT("Reject explicit outline"), Outline.IsValid());
	TestFalse(TEXT("Reject changed table id"), Other.IsValid());

	FSlateBrush Larger = Reference;

	Larger.ImageSize.X += 1;
	TestFalse(TEXT("Color comparison preserves image size checks"), Appearance::SameBrush(Reference, Larger));
	TestTrue(TEXT("Fixed color override remains explicit"), Literal && Literal->AsObject()->HasField(TEXT("tint"))
		&& (Literal->AsObject()->HasTypedField<EJson::Array>(TEXT("tint"))
			|| Literal->AsObject()->GetObjectField(TEXT("tint"))->HasField(TEXT("specified"))));
	return true;
}

#endif
