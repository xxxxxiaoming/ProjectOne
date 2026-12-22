#include "Writeback/LayoutSaveListener.h"

#include "AutoBlueprintText.h"
#include "AutoBlueprintEditorContext.h"
#include "AutoBlueprintLog.h"
#include "AutoBlueprintSubsystem.h"
#include "DesktopPlatformModule.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "IDesktopPlatform.h"
#include "Misc/App.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "WidgetBlueprint.h"
#include "Writeback/LayoutWriteback.h"

namespace AutoBlueprint
{
	void FLayoutSaveListener::Start()
	{
		FCoreUObjectDelegates::OnObjectPreSave.AddRaw(this, &FLayoutSaveListener::BeforeSave);
		UPackage::PackageSavedWithContextEvent.AddRaw(this, &FLayoutSaveListener::AfterSave);
	}

	void FLayoutSaveListener::Stop()
	{
		FCoreUObjectDelegates::OnObjectPreSave.RemoveAll(this);
		UPackage::PackageSavedWithContextEvent.RemoveAll(this);
		FTSTicker::RemoveTicker(TickHandle);
		TickHandle.Reset();
		Saving.Reset();
		Saved.Reset();
	}

	void FLayoutSaveListener::BeforeSave(UObject* Object, FObjectPreSaveContext Context)
	{
		UWidgetBlueprint* Blueprint = Cast<UWidgetBlueprint>(Object);

		if (!Blueprint || !IsInGameThread() || !Blueprint->IsAsset())
		{
			return;
		}

		UPackage* Package = Blueprint->GetOutermost();

		Saving.Remove(Package);
		if (!Package->IsDirty() || !Context.IsUpdatingLoadedPath() || Context.IsCooking() || Context.IsProceduralSave()
			|| (Context.GetSaveFlags() & (SAVE_FromAutosave | SAVE_KeepDirty))
			|| !GEditor || GEditor->IsPlaySessionInProgress() || IsRunningCommandlet() || FApp::IsUnattended()
			|| GIsRunningUnattendedScript || IsEngineExitRequested() || !FSlateApplication::IsInitialized())
		{
			return;
		}

		const UAutoBlueprintSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAutoBlueprintSubsystem>();
		const FString Relative = GetBoundLayoutSource(*Blueprint);

		if (Subsystem && !Subsystem->IsBuildingLayout() && !Relative.IsEmpty())
		{
			Saving.Add(Package, FPendingSave{Blueprint, Relative});
		}
	}

	void FLayoutSaveListener::AfterSave(const FString& Filename, UPackage* Package, FObjectPostSaveContext Context)
	{
		FPendingSave Pending;

		if (!IsInGameThread() || !Saving.RemoveAndCopyValue(Package, Pending) || !Context.SaveSucceeded()
			|| !Context.IsUpdatingLoadedPath() || Context.IsProceduralSave() || (Context.GetSaveFlags() & SAVE_FromAutosave))
		{
			return;
		}

		Saved.RemoveAll([&Pending](const FPendingSave& Prior) { return Prior.Blueprint == Pending.Blueprint; });
		Saved.Add(MoveTemp(Pending));
		if (!TickHandle.IsValid())
		{
			TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FLayoutSaveListener::PromptAfterSave));
		}
	}

	bool FLayoutSaveListener::PromptAfterSave(float)
	{
		if (GIsSavingPackage || IsGarbageCollecting())
		{
			return true;
		}

		TArray<FPendingSave> Batch = MoveTemp(Saved);

		for (const FPendingSave& Item : Batch)
		{
			UWidgetBlueprint* Blueprint = Item.Blueprint.Get();

			if (!Blueprint || Blueprint->GetOutermost()->IsDirty() || GetBoundLayoutSource(*Blueprint) != Item.Relative
				|| IsEngineExitRequested() || !FSlateApplication::IsInitialized())
			{
				continue;
			}

			const FString Prompt = FText::Format(UiText(
				TEXT("{0} saved. Overwrite this layout JSON?\n\n{1}\n\nYes replaces the entire widget tree, instance overrides, asset references (object_path), description and tags.\nNo keeps the JSON unchanged."),
				TEXT("{0} 已保存。是否覆盖这份布局 JSON？\n\n{1}\n\n是：用当前蓝图替换整棵控件树、实例属性、资源引用（object_path）、描述和标签。\n否：仅保存蓝图。")),
				FText::FromString(Blueprint->GetName()), FText::FromString(Item.Relative)).ToString();

			if (FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, FText::FromString(Prompt)) != EAppReturnType::Yes)
			{
				continue;
			}

			FString Error;
			FInstanceReport Report;

			Blueprint = Item.Blueprint.Get();
			if (!Blueprint || !OverwriteBoundLayout(*Blueprint, Item.Relative, Error, &Report))
			{
				FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Ui(TEXT("Blueprint saved. JSON unchanged.\n"), TEXT("蓝图已保存；JSON 未更新。\n")) + Item.Relative + TEXT("\n") + Error));
			}
			else if (!Report.Warnings.IsEmpty())
			{
				FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Report.Summary(Item.Relative)));
			}
		}

		if (!Saved.IsEmpty())
		{
			return true;
		}

		TickHandle.Reset();
		return false;
	}

	void FLayoutSaveListener::BindExisting(const TArray<FString>& Args)
	{
		FString Code;
		FString Error;

		if ((Args.Num() != 1 && Args.Num() != 2) || !CheckEditorContext(Code, Error) || FApp::IsUnattended() || GIsRunningUnattendedScript || !FSlateApplication::IsInitialized())
		{
			UE_LOG(LogAutoBlueprint, Error, TEXT("Use AutoBlueprint.BindLayout /Game/UI/.../WBP_Name [export_target_package] in the editor. %s"), *Error);
			return;
		}

		const FString& Package = Args[0];
		const FString Target = Args.Num() == 2 ? Args[1] : Package;

		if (!Package.StartsWith(TEXT("/Game/")) || !FPackageName::IsValidLongPackageName(Package)
			|| !Target.StartsWith(TEXT("/Game/UI/"), ESearchCase::CaseSensitive) || !FPackageName::IsValidLongPackageName(Target))
		{
			UE_LOG(LogAutoBlueprint, Error, TEXT("Expected a project Widget Blueprint and a target below /Game/UI/."));
			return;
		}

		const FString Path = Package + TEXT(".") + FPackageName::GetLongPackageAssetName(Package);
		TWeakObjectPtr<UWidgetBlueprint> Blueprint = LoadObject<UWidgetBlueprint>(nullptr, *Path);
		IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();

		if (!Blueprint.IsValid() || !Desktop)
		{
			UE_LOG(LogAutoBlueprint, Error, TEXT("Cannot open the layout picker for %s"), *Path);
			return;
		}

		const FString Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
		TArray<FString> Files;

		if (!Desktop->OpenFileDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
			Ui(TEXT("Link source layout"), TEXT("关联源布局")), FPaths::Combine(Project, TEXT("UIBlueprintLayouts")), FString(),
			Ui(TEXT("Layout JSON (*.json)|*.json"), TEXT("布局 JSON (*.json)|*.json")), EFileDialogFlags::None, Files) || Files.Num() != 1)
		{
			return;
		}

		FString Relative = FPaths::ConvertRelativePathToFull(Files[0]);
		FString Candidate;

		if (!FPaths::MakePathRelativeTo(Relative, *FPaths::GetProjectFilePath()) || !Blueprint.IsValid()
			|| !PrepareLayoutWriteback(*Blueprint.Get(), Relative, Candidate, Error, Target))
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Ui(TEXT("Link failed. "), TEXT("关联失败。")) + Error));
			return;
		}

		if (Target != Package)
		{
			const FString Prompt = FText::Format(UiText(
				TEXT("Link {0} to {1}?\nSaving this Blueprint can overwrite the layout. The generation target remains {2}."),
				TEXT("将 {0} 关联到 {1}？\n保存源蓝图时可覆盖该布局，重新生成的目标仍为 {2}。")),
				FText::FromString(Package), FText::FromString(Relative), FText::FromString(Target)).ToString();

			if (FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, FText::FromString(Prompt)) != EAppReturnType::Yes
				|| !Blueprint.IsValid())
			{
				return;
			}
		}

		BindLayoutSource(*Blueprint.Get(), Relative, Target);
		Blueprint->MarkPackageDirty();
		UE_LOG(LogAutoBlueprint, Log, TEXT("Bound %s to %s. Save the Blueprint to persist this association."), *Path, *Relative);
	}
}
