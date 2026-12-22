#include "Writeback/LayoutWriteback.h"

#include "AssetIndex/ComponentMetadata.h"
#include "AutoBlueprintLog.h"
#include "AutoBlueprintText.h"
#include "Blueprint/WidgetTree.h"
#include "HAL/FileManager.h"
#include "Layout/LayoutSchemaValidator.h"
#include "Layout/LayoutValidation.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"
#include "WidgetBlueprint.h"
#include "Writeback/LayoutDiagnosticText.h"
#include "Writeback/LayoutExport.h"
#include "Writeback/LayoutFidelity.h"
#include "Writeback/LayoutTemplate.h"
#include <filesystem>

namespace AutoBlueprint
{
	namespace WritebackFile
	{
		const FName SourceKey(TEXT("AutoBlueprint.LayoutSource"));
		const FName TargetKey(TEXT("AutoBlueprint.LayoutTarget"));
		const FName OwnerKey(TEXT("AutoBlueprint.LayoutOwner"));

		std::filesystem::path NativePath(const FString& Path)
		{
#if PLATFORM_WINDOWS
			return std::filesystem::path(*Path);
#else
			return std::filesystem::path(TCHAR_TO_UTF8(*Path));
#endif
		}

		FString ValidationError(const FAutoBlueprintValidationResult& Result)
		{
			if (Result.Diagnostics.IsEmpty())
			{
				return Ui(TEXT("Layout validation failed."), TEXT("布局校验失败。"));
			}

			const FAutoBlueprintDiagnostic& D = Result.Diagnostics[0];

			return LayoutDiagnosticText(D);
		}

		bool Validate(const FString& Json, FString& Error, FLayoutSpec* Exported = nullptr)
		{
			TSharedPtr<FJsonObject> Copy;
			FAutoBlueprintValidationResult Result;

			// The schema validator inserts defaults. Never serialize this copy over the author's file.
			if (!ParseLayoutDocument(Json, Copy, Result)
				|| !(Exported ? ValidateWritebackDocument(Copy, Result, *Exported) : ValidateLayoutStructure(Copy, Result)))
			{
				Error = ValidationError(Result);
				return false;
			}

			return true;
		}

		bool Read(const FString& Relative, FString& Json, FString& Error)
		{
			FAutoBlueprintValidationResult Result;

			if (!IsWritableLayoutPath(Relative) || !ReadLayoutFile(Relative, Json, Result))
			{
				Error = Ui(TEXT("Choose an existing readable JSON file under UIBlueprintLayouts (up to 1 MiB)."), TEXT("请选择 UIBlueprintLayouts 下现有且可读的 JSON（最大 1 MiB）。"));
				return false;
			}

			return true;
		}

		bool ProjectDocument(UWidgetBlueprint& Blueprint, const FString& Original, const FString& ExpectedPackage,
			FString& Candidate, FString& Error, FInstanceReport& Report)
		{
			FAutoBlueprintValidationResult Result;
			TSharedPtr<FJsonObject> Document;

			if (!Validate(Original, Error))
			{
				return false;
			}

			if (!ParseLayoutDocument(Original, Document, Result)
				|| Document->GetObjectField(TEXT("asset"))->GetStringField(TEXT("package_path")) != ExpectedPackage)
			{
				Error = Ui(TEXT("Source asset.package_path differs from the expected target. Specify the exported target package in BindLayout."), TEXT("源布局的 asset.package_path 与预期目标不一致。关联导出的布局时请在 BindLayout 中指定目标包名。"));
				return false;
			}

			return BuildCandidate(Blueprint, Document.ToSharedRef(), ETarget::Existing, Candidate, Error, Report);
		}

		bool BuildCandidate(UWidgetBlueprint& Blueprint, const TSharedRef<FJsonObject>& Document,
			ETarget Target, FString& Candidate, FString& Error, FInstanceReport& Report)
		{
			if (!Blueprint.WidgetTree || !Blueprint.WidgetTree->NamedSlotBindings.IsEmpty())
			{
				Error = Blueprint.GetName() + Ui(TEXT(" - Missing WidgetTree or unsupported inherited NamedSlotBindings."), TEXT("：缺少 WidgetTree 或包含无法导出的继承 NamedSlotBindings。"));
				return false;
			}

			UWidget* Root = Blueprint.WidgetTree->RootWidget.Get();

			if (!AssetIndex::ExportComponentMetadata(Blueprint, *Document->GetObjectField(TEXT("asset")), Error)
				|| !LayoutTemplate::ExportTree(*Document, Root, Error, Report))
			{
				return false;
			}

			Candidate.Reset();
			if (!FJsonSerializer::Serialize(Document, TJsonWriterFactory<>::Create(&Candidate))
				|| FTCHARToUTF8(*Candidate).Length() > 1024 * 1024)
			{
				Error = Ui(TEXT("Layout cannot be encoded or exceeds 1 MiB."), TEXT("布局无法编码或超过 1 MiB。"));
				return false;
			}

			FLayoutSpec Exported;

			if (Target == ETarget::CreateOnly)
			{
				const FAutoBlueprintValidationResult Check = ValidateLayoutJson(Candidate, Exported);

				if (!Check.bValid)
				{
					Error = ValidationError(Check);
					return false;
				}
			}
			else if (!Validate(Candidate, Error, &Exported))
			{
				return false;
			}

			return VerifyLayoutFidelity(*Root, Exported, Error, Report);
		}

		FString BoundTarget(UWidgetBlueprint& Blueprint)
		{
			const FString Target = Blueprint.GetOutermost()->GetMetaData()->GetValue(&Blueprint, TargetKey);

			// Assets bound before independent export implicitly target their own package.
			return Target.IsEmpty() ? Blueprint.GetOutermost()->GetName() : Target;
		}
	}

	void BindLayoutSource(UWidgetBlueprint& Blueprint, const FString& Relative, const FString& TargetPackage)
	{
		UMetaData* Meta = Blueprint.GetOutermost()->GetMetaData();

		Meta->SetValue(&Blueprint, WritebackFile::SourceKey, *Relative);

		if (TargetPackage.IsEmpty() || TargetPackage == Blueprint.GetOutermost()->GetName())
		{
			Meta->RemoveValue(&Blueprint, WritebackFile::TargetKey);
		}
		else
		{
			Meta->SetValue(&Blueprint, WritebackFile::TargetKey, *TargetPackage);
		}

		Meta->SetValue(&Blueprint, WritebackFile::OwnerKey, *Blueprint.GetPathName());
	}

	FString GetBoundLayoutSource(UWidgetBlueprint& Blueprint)
	{
		UPackage* Package = Blueprint.GetOutermost();

		if (Package->HasMetaData())
		{
			UMetaData* Meta = Package->GetMetaData();

			if (Meta->GetValue(&Blueprint, WritebackFile::OwnerKey) == Blueprint.GetPathName())
			{
				return Meta->GetValue(&Blueprint, WritebackFile::SourceKey);
			}
		}

		return FString();
	}

	bool PrepareLayoutWriteback(UWidgetBlueprint& Blueprint, const FString& Relative, FString& Candidate, FString& Error,
		const FString& TargetPackage)
	{
		FInstanceReport Preview;
		const FString Expected = TargetPackage.IsEmpty() ? Blueprint.GetOutermost()->GetName() : TargetPackage;
		FString Original;

		return WritebackFile::Read(Relative, Original, Error)
			&& WritebackFile::ProjectDocument(Blueprint, Original, Expected, Candidate, Error, Preview);
	}

	bool OverwriteBoundLayout(UWidgetBlueprint& Blueprint, const FString& Relative, FString& Error,
		FInstanceReport* Published)
	{
		FInstanceReport Report;
		FString Candidate;

		Error.Reset();
		if (Published)
		{
			*Published = FInstanceReport();
		}

		ON_SCOPE_EXIT
		{
			if (!Error.IsEmpty())
			{
				UE_LOG(LogAutoBlueprint, Warning, TEXT("LAYOUT_WRITEBACK_FAILED %s %s %s"), *Blueprint.GetPathName(), *Relative, *Error);
			}
		};

		if (Blueprint.GetOutermost()->IsDirty() || Relative.IsEmpty() || GetBoundLayoutSource(Blueprint) != Relative)
		{
			Error = Ui(TEXT("Blueprint or layout association changed. Save the Blueprint again."), TEXT("蓝图或来源关联已变更，请重新保存蓝图。"));
			return false;
		}

		const FString Target = WritebackFile::BoundTarget(Blueprint);
		FString Original;

		if (!WritebackFile::Read(Relative, Original, Error)
			|| !WritebackFile::ProjectDocument(Blueprint, Original, Target, Candidate, Error, Report))
		{
			return false;
		}

		const FString Full = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Relative);
		const FString Temporary = Full + TEXT(".") + FGuid::NewGuid().ToString() + TEXT(".tmp");
		IFileManager& Files = IFileManager::Get();
		const auto Destination = WritebackFile::NativePath(Full);
		const FString LayoutDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), TEXT("UIBlueprintLayouts"));
		std::error_code Status;
		const auto Root = std::filesystem::canonical(WritebackFile::NativePath(LayoutDirectory), Status);

		if (Status)
		{
			Error = Ui(TEXT("Cannot access the layout directory."), TEXT("无法访问布局目录。"));
			return false;
		}

		const auto Resolved = std::filesystem::canonical(Destination, Status);
		const auto WithinRoot = Resolved.lexically_relative(Root);
		const bool bLink = std::filesystem::is_symlink(Destination, Status);

		if (Status || bLink || WithinRoot.empty() || *WithinRoot.begin() == ".." || Files.IsReadOnly(*Full))
		{
			Error = Ui(TEXT("The source is read-only, inaccessible or outside the layout directory."), TEXT("源文件只读、无法访问或位于布局目录之外。"));
			return false;
		}

		ON_SCOPE_EXIT
		{
			Files.Delete(*Temporary, false);
		};

		if (!FFileHelper::SaveStringToFile(Candidate, *Temporary, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			Error = Ui(TEXT("Cannot write the temporary layout file."), TEXT("无法写入临时布局文件。"));
			return false;
		}

		FString Latest;

		if (Blueprint.GetOutermost()->IsDirty() || !GetBoundLayoutSource(Blueprint).Equals(Relative, ESearchCase::CaseSensitive)
			|| WritebackFile::BoundTarget(Blueprint) != Target
			|| !WritebackFile::Read(Relative, Latest, Error) || !Latest.Equals(Original, ESearchCase::CaseSensitive))
		{
			Error = Ui(TEXT("The source layout changed or became unreadable. Save again and confirm."), TEXT("源布局刚刚发生变更或已不可读，请重新保存并确认。"));
			return false;
		}

		// Same-directory rename replaces the destination atomically. Never delete the source first.
		std::filesystem::rename(WritebackFile::NativePath(Temporary), Destination, Status);
		if (Status)
		{
			Error = Ui(TEXT("Cannot replace the source file. Check permissions and file locks."), TEXT("无法替换源文件，请检查文件权限或占用状态。"));
			return false;
		}

		Report.Published(Blueprint.GetPathName(), Relative);

		if (Published)
		{
			*Published = MoveTemp(Report);
		}

		return true;
	}
}
