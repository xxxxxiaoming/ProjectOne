#include "AssetIndex/AutoBlueprintIndexSettings.h"

#include "AssetIndex/AssetIndexActions.h"
#include "AssetIndex/AssetIndexStore.h"
#include "AssetIndex/ComponentMenu.h"
#include "AutoBlueprintText.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"

namespace AutoBlueprint::AssetIndex
{
	static bool NormalizeList(TArray<FString>& Directories)
	{
		TArray<FString> Result;

		for (FString& Path : Directories)
		{
			Path.TrimStartAndEndInline();

			if (Path.IsEmpty())
			{
				continue;
			}

			Path.RemoveFromEnd(TEXT("/"));

			if (!(Path + TEXT("/")).StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive)
				|| Path.Len() >= NAME_SIZE || Path.Contains(TEXT("//"))
				|| !FPackageName::IsValidLongPackageName(Path + TEXT("/Asset")))
			{
				return false;
			}

			Result.AddUnique(Path + TEXT("/"));
		}

		Result.Sort();
		Directories = MoveTemp(Result);
		return true;
	}

	bool FScope::Normalize()
	{
		return NormalizeList(Include) && !Include.IsEmpty() && NormalizeList(Exclude);
	}

	static bool IsAutomationAsset(const FString& Path)
	{
		const FString Root = TEXT("/Game/UI/AutoBlueprintTests/");

		if (!Path.StartsWith(Root))
		{
			return false;
		}

		// Blueprint tests also create assets directly in AutoBlueprintTests, outside Pn_GUID folders.
		const FString Name = FPackageName::ObjectPathToObjectName(Path);

		if (Name.StartsWith(TEXT("WBP_")))
		{
			TArray<FString> Parts;

			Name.ParseIntoArray(Parts, TEXT("_"));

			for (const FString& Part : Parts)
			{
				FGuid Token;

				if (FGuid::ParseExact(Part, EGuidFormats::Digits, Token))
				{
					return true;
				}
			}
		}

		FString Directory;
		FString Rest;
		FString Phase;
		FString Guid;
		FGuid Id;

		return Path.Mid(Root.Len()).Split(TEXT("/"), &Directory, &Rest)
			&& Directory.Split(TEXT("_"), &Phase, &Guid) && Phase.StartsWith(TEXT("P"))
			&& Phase.Len() > 1 && Phase.Mid(1).IsNumeric() && FGuid::ParseExact(Guid, EGuidFormats::Digits, Id);
	}

	bool FScope::Contains(const FString& ObjectPath) const
	{
		const auto Under = [&ObjectPath](const FString& Directory)
		{
			return ObjectPath.StartsWith(Directory);
		};

		return Include.ContainsByPredicate(Under) && !Exclude.ContainsByPredicate(Under) && !IsAutomationAsset(ObjectPath);
	}

	bool FScope::Expands(const FScope& Previous) const
	{
		// A newly covered subtree starts at a new inclusion or a previously excluded directory.
		const auto NewlyIncluded = [this, &Previous](const FString& Directory)
		{
			return Contains(Directory) && !Previous.Contains(Directory);
		};

		return Include.ContainsByPredicate(NewlyIncluded) || Previous.Exclude.ContainsByPredicate(NewlyIncluded);
	}

	bool ReadScope(FScope& Scope)
	{
		// Re-read the shared file, including changes made by a Git checkout while the editor is open.
		FConfigFile Config;
		const FString File = GetDefault<UAutoBlueprintIndexSettings>()->GetDefaultConfigFilename();
		const FString Section = UAutoBlueprintIndexSettings::StaticClass()->GetPathName();

		Scope = FScope();

		if (FPaths::FileExists(File) && !Config.Combine(File))
		{
			return false;
		}

		if (Config.Contains(Section))
		{
			Config.GetArray(*Section, TEXT("IncludeDirectories"), Scope.Include);
			Config.GetArray(*Section, TEXT("ExcludeDirectories"), Scope.Exclude);
		}
		else
		{
			Scope.Include.Add(TEXT("/Game/UI/"));
		}

		return Scope.Normalize();
	}

	bool FScope::IsCurrent() const
	{
		FScope Current;

		return ReadScope(Current) && Include == Current.Include && Exclude == Current.Exclude;
	}

	static bool ApplyScope(const FScope& Before, const FScope& After, FString& Error)
	{
		const FString File = IndexFilename();
		FSnapshot Original;

		if (!ReadIndex(File, Original, Error))
		{
			Error = File + TEXT("\n") + Error;
			return false;
		}

		FRecords Updated = Original.Records;
		TMap<FString, int32> Counts;

		for (const auto& Pair : Original.Records)
		{
			if (Before.Contains(Pair.Key) && !After.Contains(Pair.Key))
			{
				++Counts.FindOrAdd(FPaths::GetPath(Pair.Key));
				Updated.Remove(Pair.Key);
			}
		}

		if (!Counts.IsEmpty())
		{
			TArray<FString> Directories;
			FString Prompt = Ui(TEXT("Remove these index entries? Assets are kept. Total: "), TEXT("是否移除以下索引记录？保留实际资产。共 "));

			Prompt += FString::FromInt(Original.Records.Num() - Updated.Num());
			Counts.GetKeys(Directories);
			Directories.Sort();

			for (const FString& Path : Directories)
			{
				Prompt += FString::Printf(TEXT("\n%s   (%d)"), *Path, Counts.FindChecked(Path));
			}

			if (FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, FText::FromString(Prompt)) != EAppReturnType::Yes)
			{
				return false;
			}
		}

		if (!Before.IsCurrent() || !Original.Matches(File))
		{
			Error = Ui(TEXT("The configuration or index changed. Review and apply again."), TEXT("设置或索引已变化，请核对后重新应用。"));
			return false;
		}

		UAutoBlueprintIndexSettings* Settings = GetMutableDefault<UAutoBlueprintIndexSettings>();

		Settings->IncludeDirectories = After.Include;
		Settings->ExcludeDirectories = After.Exclude;

		if (!Settings->TryUpdateDefaultConfigFile() || !After.IsCurrent())
		{
			Settings->IncludeDirectories = Before.Include;
			Settings->ExcludeDirectories = Before.Exclude;
			Error = Ui(TEXT("Cannot verify Config/DefaultGame.ini. Index unchanged."), TEXT("未能确认 Config/DefaultGame.ini 已保存，索引未改动。"));
			return false;
		}

		if (!Counts.IsEmpty() && WriteIndex(File, Original, Updated, Error) != EWriteResult::Success)
		{
			Error = FString(Ui(TEXT("Settings saved. Index unchanged. Review Clean Asset Index.\n"),
				TEXT("设置已保存，索引未更新。请检查「清理失效索引」。\n"))) + File + TEXT("\n") + Error;
			return false;
		}

		return true;
	}

	static TSharedRef<SWidget> MakeSettings()
	{
		FScope Initial;

		ReadScope(Initial);

		const auto Include = SNew(SMultiLineEditableTextBox).Text(FText::FromString(FString::Join(Initial.Include, TEXT("\n"))));
		const auto Exclude = SNew(SMultiLineEditableTextBox).Text(FText::FromString(FString::Join(Initial.Exclude, TEXT("\n"))));

		auto Apply = [Include, Exclude, Initial]() mutable
		{
			FScope Edited;
			FString Error;

			Include->GetText().ToString().ParseIntoArrayLines(Edited.Include);
			Exclude->GetText().ToString().ParseIntoArrayLines(Edited.Exclude);

			if (!Edited.Normalize())
			{
				Error = Ui(TEXT("Use directories under /Game and include at least one directory."), TEXT("请使用 /Game 下的目录，至少包含一个目录。"));
			}
			else
			{
				if (ApplyScope(Initial, Edited, Error))
				{
					if (Edited.Expands(Initial))
					{
						if (OfferRebuild())
						{
							Rebuild();
						}
					}
					else
					{
						Error = Ui(TEXT("Saved to Config/DefaultGame.ini."), TEXT("已保存至 Config/DefaultGame.ini。"));
					}
				}

				ReadScope(Initial);
				Include->SetText(FText::FromString(FString::Join(Initial.Include, TEXT("\n"))));
				Exclude->SetText(FText::FromString(FString::Join(Initial.Exclude, TEXT("\n"))));
			}

			if (!Error.IsEmpty())
			{
				FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Error));
			}

			return FReply::Handled();
		};

		return SNew(SScrollBox)
			+ SScrollBox::Slot().Padding(12)
			[
				SNew(STextBlock).AutoWrapText(true).Text_Lambda([]
				{
					return UiText(TEXT("Asset index · One /Game directory per line. Exclusions take priority. Share Config/DefaultGame.ini via Git."),
						TEXT("资源索引 · 每行一个 /Game 目录，排除优先。通过 Git 共享 Config/DefaultGame.ini。"));
				})
			]
			+ SScrollBox::Slot().Padding(12, 4)
			[
				SNew(STextBlock).Text_Lambda([]
				{
					return UiText(TEXT("Include directories"), TEXT("包含目录"));
				})
			]
			+ SScrollBox::Slot().Padding(12, 4)
			[
				SNew(SBox).MinDesiredHeight(90)[Include]
			]
			+ SScrollBox::Slot().Padding(12, 4)
			[
				SNew(STextBlock).Text_Lambda([]
				{
					return UiText(TEXT("Exclude directories"), TEXT("排除目录"));
				})
			]
			+ SScrollBox::Slot().Padding(12, 4)
			[
				SNew(SBox).MinDesiredHeight(90)[Exclude]
			]
			+ SScrollBox::Slot().Padding(12).HAlign(HAlign_Left)
			[
				SNew(SButton).Text_Lambda([]
				{
					return UiText(TEXT("Apply directories"), TEXT("应用目录设置"));
				}).OnClicked_Lambda(Apply)
			]
			+ SScrollBox::Slot().Padding(12, 4).HAlign(HAlign_Left)
			[
				SNew(SButton).Text_Lambda([]
				{
					return UiText(TEXT("Rebuild Asset Index…"), TEXT("重建资源索引…"));
				}).OnClicked_Lambda([]
				{
					Rebuild();
					return FReply::Handled();
				})
			]
			+ SScrollBox::Slot().Padding(12, 4).HAlign(HAlign_Left)
			[
				SNew(SButton).Text_Lambda([]
				{
					return UiText(TEXT("Clean Asset Index…"), TEXT("清理失效索引…"));
				}).OnClicked_Lambda([]
				{
					Clean();
					return FReply::Handled();
				})
			];
	}
}

FName UAutoBlueprintIndexSettings::GetCategoryName() const
{
	return TEXT("Plugins");
}

FText UAutoBlueprintIndexSettings::GetSectionText() const
{
	return FText::FromString(TEXT("AutoBlueprint"));
}

FText UAutoBlueprintIndexSettings::GetSectionDescription() const
{
	return AutoBlueprint::UiText(TEXT("Shared asset index"), TEXT("共享资源索引"));
}

TSharedPtr<SWidget> UAutoBlueprintIndexSettings::GetCustomSettingsWidget() const
{
	SettingsPage = AutoBlueprint::AssetIndex::MakeSettings();

	return SettingsPage;
}
