#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetIndex/AssetIndexStore.h"
#include "AssetIndex/ResourceIndex.h"
#include "Assets/ResolvedResources.h"
#include "Assets/ResourceType.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Internationalization/StringTable.h"
#include "Internationalization/StringTableCore.h"
#include "Layout/LayoutValidation.h"
#include "Widgets/AppearanceValues.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintTableFileTest, "AutoBlueprint.InstanceResources.TableFiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintTableFileTest::RunTest(const FString& Parameters)
{
	using namespace AutoBlueprint::AssetIndex;

	const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir(), TEXT("AutoBlueprint/Tests")) / Id;
	const FString File = Directory / TEXT("AssetIndex.json");
	const FString PackageName = TEXT("/Game/UI/AutoBlueprintTests/P11_") + Id + TEXT("/ST_UI");
	TStrongObjectPtr<UPackage> Package(CreatePackage(*PackageName));
	TStrongObjectPtr<UStringTable> Table(NewObject<UStringTable>(Package.Get(), TEXT("ST_UI"), RF_Public));
	const FString Path = Table->GetPathName();
	IFileManager& Files = IFileManager::Get();

	ON_SCOPE_EXIT
	{
		Package->SetDirtyFlag(false);
		Files.DeleteDirectory(*Directory, false, true);
	};

	const FString Legacy = TEXT("{\"version\":1,\"assets\":{\"/Game/UI/T.T\":{\"name\":\"T\",\"object_path\":\"/Game/UI/T.T\",\"type\":\"Texture2D\",\"properties\":{}}}}");
	FString Error;
	FSnapshot Original;
	FRecords Found;
	FTableWrites Plan;

	Table->GetMutableStringTable()->SetNamespace(TEXT("UI"));
	Table->GetMutableStringTable()->SetSourceString(TEXT("Confirm"), TEXT("确认"));
	Table->GetMutableStringTable()->SetSourceString(TEXT("confirm"), TEXT("接受"));
	Table->GetMutableStringTable()->SetSourceString(TEXT("Accept"), TEXT("确认"));

	if (!TestTrue(TEXT("Prepare v1 migration"), Files.MakeDirectory(*Directory, true)
		&& FFileHelper::SaveStringToFile(Legacy, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
		&& ReadIndex(File, Original, Error) && Original.Version == 1 && DescribeResource(*Table.Get(), Found.Add(Path))
		&& Plan.Prepare(File, Found, Error) && Plan.Changes.Num() == 1))
	{
		AddError(Error);
		return false;
	}

	const FString Detail = Plan.Files[0].File;
	FSnapshot Mixed;

	TestTrue(TEXT("Preview is read-only"), Original.Matches(File) && !Files.FileExists(*Detail));

	if (!TestTrue(TEXT("Merge all versions"), MergeSaved(File, Found, Error) && ReadIndex(File, Mixed, Error)
		&& Mixed.Version == 2 && Mixed.Records.Num() == 2 && Mixed.Records.Contains(Path) && Files.FileExists(*Detail)))
	{
		AddError(Error);
		return false;
	}

	TestTrue(TEXT("Identical table skipped"), Plan.Prepare(File, Found, Error) && Plan.Changes.IsEmpty());
	Table->GetMutableStringTable()->SetSourceString(TEXT("Confirm"), TEXT("确定"));

	if (!TestTrue(TEXT("Detect text-only edit"), DescribeResource(*Table.Get(), Found.FindChecked(Path))
		&& Plan.Prepare(File, Found, Error) && Plan.Changes.Num() == 1))
	{
		return false;
	}

	TestTrue(TEXT("Only the detail changes"), MergeSaved(File, Found, Error) && Mixed.Matches(File) && !Plan.Matches(File));
	TestTrue(TEXT("Stale confirmation rejected"), WriteIndex(File, Mixed, Mixed.Records, Error, Plan) == EWriteResult::Changed);

	FString Json;

	TestTrue(TEXT("Uses source text"), FFileHelper::LoadFileToString(Json, *Detail) && Json.Contains(TEXT("确定")) && Json.Contains(TEXT("接受")));
	TestTrue(TEXT("Repair missing file"), Files.Delete(*Detail) && MergeSaved(File, Found, Error) && Files.FileExists(*Detail));
	TestTrue(TEXT("Simulate unrelated content"), FFileHelper::SaveStringToFile(TEXT("{}"), *Detail));
	TestFalse(TEXT("Never overwrite invalid detail"), MergeSaved(File, Found, Error));
	TestTrue(TEXT("Both inputs preserved"), FFileHelper::LoadFileToString(Json, *Detail) && Json == TEXT("{}") && Mixed.Matches(File));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoBlueprintResourceUseTest, "AutoBlueprint.InstanceResources.ResourceUses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAutoBlueprintResourceUseTest::RunTest(const FString& Parameters)
{
	using namespace AutoBlueprint;
	using namespace AutoBlueprint::AssetIndex;

	const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Root = TEXT("/Game/UI/AutoBlueprintTests/P11_") + Id;
	TStrongObjectPtr<UPackage> Package(CreatePackage(*(Root / TEXT("M_Button"))));
	TStrongObjectPtr<UMaterial> Base(NewObject<UMaterial>(Package.Get(), TEXT("M_Button"), RF_Public));
	TStrongObjectPtr<UMaterialInstanceConstant> Instance(NewObject<UMaterialInstanceConstant>());
	TStrongObjectPtr<UPackage> TablePackage(CreatePackage(*(Root / TEXT("ST_UI"))));
	TStrongObjectPtr<UStringTable> Table(NewObject<UStringTable>(TablePackage.Get(), TEXT("ST_UI"), RF_Public));

	ON_SCOPE_EXIT
	{
		Package->SetDirtyFlag(false);
		TablePackage->SetDirtyFlag(false);
	};

	Base->MaterialDomain = MD_UI;
	Instance->Parent = Base.Get();

	FIndexRecord Material;
	FIndexRecord Derived;

	TestTrue(TEXT("Index material and direct parent"), DescribeResource(*Base.Get(), Material)
		&& DescribeResource(*Instance.Get(), Derived) && Derived.Properties->GetStringField(TEXT("parent")) == Base->GetPathName());
	TestTrue(TEXT("UI instance is brush-compatible"), MatchesResourceUse(Derived.Type, MaterialDomainName(*Instance.Get()), EResourceUse::Brush));

	Base->MaterialDomain = MD_Surface;

	TestFalse(TEXT("Surface instance cannot be used for UI"), MatchesResourceUse(Derived.Type, MaterialDomainName(*Instance.Get()), EResourceUse::Brush));
	TestTrue(TEXT("Plain material property allows Surface"), MatchesResourceUse(Derived.Type, TEXT("Surface"), EResourceUse::Material));
	TestFalse(TEXT("Base material is not a material instance"), MatchesResourceUse(Material.Type, TEXT("UI"), EResourceUse::MaterialInstance));

	const FString Target = Root / TEXT("WBP_Target");
	const FString Prefix = FString::Printf(TEXT("{\"schema_version\":1,\"asset\":{\"package_path\":\"%s\"},\"design\":{\"width\":640,\"height\":480},")
		TEXT("\"resources\":{\"table\":{\"object_path\":\"%s\"},\"mat\":{\"object_path\":\"%s\"},\"other\":{\"object_path\":\"%s\"}},")
		TEXT("\"root\":{\"name\":\"Root\",\"is_variable\":false,"), *Target, *Table->GetPathName(), *Base->GetPathName(), *Base->GetPathName());
	FLayoutSpec Layout;
	FResolvedResources Resources;
	FAutoBlueprintGenerationResult Result;

	if (!TestTrue(TEXT("Resolve mixed dependencies"), ValidateLayoutJson(Prefix + TEXT("\"type\":\"CanvasPanel\"}}"), Layout).bValid
		&& Resources.Resolve(Layout, Result, true)))
	{
		return false;
	}

	TestTrue(TEXT("Alias reuse and report"), Resources.GetAsset(TEXT("table")) == Table.Get()
		&& Resources.GetAsset(TEXT("mat")) == Base.Get() && Resources.GetAsset(TEXT("other")) == Base.Get()
		&& Result.Resources.Num() == 3 && Result.Resources[0].AssetType == TEXT("Material") && Result.Resources[0].bReused);
	FResolvedResources ConflictingResources;
	FAutoBlueprintGenerationResult Conflict;

	for (FLayoutResource& Resource : Layout.Resources)
	{
		if (Resource.Alias == TEXT("other"))
		{
			Resource.AssetType = TEXT("StringTable");
		}
	}

	TestFalse(TEXT("Conflicting types for one path"), ConflictingResources.Resolve(Layout, Conflict, true));
	TestTrue(TEXT("Reject before loading"), !Conflict.Diagnostics.IsEmpty() && !Conflict.Resources[0].bAttempted);
	TestFalse(TEXT("Image rejects StringTable"), ValidateLayoutJson(Prefix
		+ TEXT("\"type\":\"Image\",\"properties\":{\"brush\":{\"resource\":\"table\"}}}}"), Layout).bValid);

	const FString Image = Prefix + TEXT("\"type\":\"Image\",\"properties\":{\"brush\":{\"resource\":\"mat\"}}}}");
	const FString Label = Prefix + TEXT("\"type\":\"TextBlock\",\"properties\":{\"text\":{\"string_table\":\"table\",\"key\":\"Buy\"}}}}");

	TestFalse(TEXT("Image rejects Surface"), ValidateLayoutJson(Image, Layout).bValid);
	Base->MaterialDomain = MD_UI;

	if (!TestTrue(TEXT("Image accepts UI material"), ValidateLayoutJson(Image, Layout).bValid))
	{
		return false;
	}

	FSlateBrush Original;

	Original.ImageSize = FVector2D(200, 80);

	const auto& Brush = *Layout.Root.Properties.Fields.FindChecked(TEXT("brush"));
	const FSlateBrush Native = Appearance::ReadBrush(Brush, Resources, Original);
	const FSlateBrush Override = Appearance::ReadBrush(Brush, Resources, Original, true);

	TestTrue(TEXT("Preserve template size for UI materials"), Native.GetResourceObject() == Base.Get()
		&& Override.GetResourceObject() == Base.Get() && Native.ImageSize.X == 200 && Override.ImageSize.Y == 80);
	TestFalse(TEXT("Missing table key"), ValidateLayoutJson(Label, Layout).bValid);
	Table->GetMutableStringTable()->SetSourceString(TEXT("Buy"), TEXT("Confirm"));

	if (!TestTrue(TEXT("Registered table key"), ValidateLayoutJson(Label, Layout).bValid))
	{
		return false;
	}

	const FText Title = Appearance::ReadText(*Layout.Root.Properties.Fields.FindChecked(TEXT("text")), Resources, GetTransientPackage());
	FName TableId;
	FString TableKey;

	TestTrue(TEXT("Table identity survives"), FTextInspector::GetTableIdAndKey(Title, TableId, TableKey)
		&& TableId == Table->GetStringTableId() && TableKey == TEXT("Buy"));
	TestFalse(TEXT("Material cannot supply text"), ValidateLayoutJson(Label.Replace(TEXT("\"string_table\":\"table\""),
		TEXT("\"string_table\":\"mat\"")), Layout).bValid);
	TestNull(TEXT("No target created"), FindPackage(nullptr, *Target));
	return true;
}

#endif
