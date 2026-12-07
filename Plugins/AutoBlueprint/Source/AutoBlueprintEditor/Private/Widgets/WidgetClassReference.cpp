#include "Widgets/WidgetClassReference.h"

#include "AutoBlueprintTypes.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Layout/LayoutSpec.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "WidgetBlueprint.h"

namespace AutoBlueprint::WidgetReferences
{
	void Report(FAutoBlueprintValidationResult& Result, const FLayoutNode& Node, const FString& Path,
		const FString& ClassPath, const TCHAR* Code, const TCHAR* Message)
	{
		if (Result.Diagnostics.Num() >= 64)
		{
			return;
		}

		FAutoBlueprintDiagnostic& Diagnostic = Result.Diagnostics.AddDefaulted_GetRef();

		Diagnostic.Code = Code;
		Diagnostic.JsonPath = Path;
		Diagnostic.WidgetName = Node.Name.ToString();
		Diagnostic.AssetPath = ClassPath;
		Diagnostic.Message = Message;
	}
}

namespace AutoBlueprint
{
	UWidgetBlueprintGeneratedClass* ResolveWidgetClassReference(const FString& Path, const FString& Target,
		const FLayoutNode& Node, const FString& Field, FAutoBlueprintValidationResult& Result)
	{
		const FString Package = FPackageName::ObjectPathToPackageName(Path);
		const FString AssetName = FPackageName::GetLongPackageAssetName(Package);
		const FString AssetPath = Package + TEXT(".") + AssetName;

		if (!Package.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive)
			|| !FPackageName::IsValidLongPackageName(Package) || !Path.Equals(AssetPath + TEXT("_C"), ESearchCase::CaseSensitive))
		{
			WidgetReferences::Report(Result, Node, Field, Path, TEXT("INVALID_WIDGET_CLASS_PATH"), TEXT("Expected /Game/.../Asset.Asset_C."));
			return nullptr;
		}

		if (Package.Equals(Target, ESearchCase::IgnoreCase))
		{
			WidgetReferences::Report(Result, Node, Field, Path, TEXT("CIRCULAR_WIDGET_REFERENCE"), TEXT("A layout cannot embed its own generated class."));
			return nullptr;
		}

		if (!FPackageName::DoesPackageExist(Package))
		{
			WidgetReferences::Report(Result, Node, Field, Path, TEXT("WIDGET_CLASS_NOT_SAVED"), TEXT("The component package must already exist on disk."));
			return nullptr;
		}

		UObject* Asset = LoadObject<UObject>(nullptr, *AssetPath, nullptr, LOAD_NoWarn | LOAD_NoRedirects);
		UWidgetBlueprint* Blueprint = Cast<UWidgetBlueprint>(Asset);
		UWidgetBlueprintGeneratedClass* Class = Blueprint ? Cast<UWidgetBlueprintGeneratedClass>(Blueprint->GeneratedClass) : nullptr;

		if (!Class || !Class->GetPathName().Equals(Path, ESearchCase::CaseSensitive) || Class->ClassGeneratedBy != Blueprint || !Class->IsChildOf(UUserWidget::StaticClass()))
		{
			WidgetReferences::Report(Result, Node, Field, Path, TEXT("INVALID_WIDGET_CLASS"), TEXT("The asset must own the specified Widget Blueprint generated class."));
			return nullptr;
		}

		if (Blueprint->GetOutermost()->IsDirty() || (Blueprint->Status != BS_UpToDate && Blueprint->Status != BS_UpToDateWithWarnings)
			|| Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
		{
			WidgetReferences::Report(Result, Node, Field, Path, TEXT("WIDGET_CLASS_NOT_READY"), TEXT("Compile and save a concrete, current component class before using it."));
			return nullptr;
		}

		if (Blueprint->HasCircularReferences().HasError())
		{
			WidgetReferences::Report(Result, Node, Field, Path, TEXT("CIRCULAR_WIDGET_REFERENCE"), TEXT("The referenced component already contains a circular composition."));
			return nullptr;
		}

		return Class;
	}
}

namespace AutoBlueprint::WidgetReferences
{
	// In general, check several things:
	// 1. Package path exists
	// 2. No circular references
	// 3. Generated class can be loaded
	// 4. name slot insertion validation
	void ValidateNode(FLayoutNode& Node, const FString& Target, TMap<FString, UWidgetBlueprintGeneratedClass*>& Cache,
		FAutoBlueprintValidationResult& Result)
	{
		if (!Node.ClassPath.IsEmpty())
		{
			UWidgetBlueprintGeneratedClass** Cached = Cache.Find(Node.ClassPath);
			UWidgetBlueprintGeneratedClass* Class = Cached ? *Cached : ResolveWidgetClassReference(Node.ClassPath, Target, Node, Node.JsonPath + TEXT(".class_path"), Result);

			if (!Class)
			{
				return;
			}

			Node.ReferencedClass.Reset(Class);
			Cache.Add(Node.ClassPath, Class);

			TArray<FName> Available;
			TSet<FName> Filled;

			Class->GetDefaultObject<UUserWidget>()->GetSlotNames(Available);
			for (const FLayoutNode& Child : Node.Children)
			{
				const FName Name(*Child.Slot.Fields.FindChecked(TEXT("name"))->String);
				const FString Path = Child.JsonPath + TEXT(".slot.name");

				if (!Available.Contains(Name))
				{
					// child inserted into a non-exist name slot
					Report(Result, Child, Path, Node.ClassPath, TEXT("UNKNOWN_NAMED_SLOT"), TEXT("The component does not expose this slot to instances."));
				}
				else if (Filled.Contains(Name))
				{
					// more than one child inserted into one name slot.
					Report(Result, Child, Path, Node.ClassPath, TEXT("DUPLICATE_NAMED_SLOT"), TEXT("Each named slot accepts one content widget."));
				}

				Filled.Add(Name);
			}
		}

		for (FLayoutNode& Child : Node.Children)
		{
			ValidateNode(Child, Target, Cache, Result);
		}
	}
}

void AutoBlueprint::ValidateWidgetClassReferences(FLayoutSpec& Layout, FAutoBlueprintValidationResult& Result)
{
	TMap<FString, UWidgetBlueprintGeneratedClass*> Cache;

	WidgetReferences::ValidateNode(Layout.Root, Layout.PackagePath, Cache, Result);
}
