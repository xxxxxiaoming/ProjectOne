#include "Writeback/LayoutWriteback.h"

#include "Blueprint/WidgetTree.h"
#include "HAL/FileManager.h"
#include "Layout/LayoutValidation.h"
#include "Layout/LayoutSchemaValidator.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"
#include "WidgetBlueprint.h"
#include "Writeback/LayoutTemplate.h"
#include "Writeback/LayoutExport.h"
#include "Writeback/LayoutFidelity.h"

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
				return TEXT("布局校验失败。");
			}

			const FAutoBlueprintDiagnostic& D = Result.Diagnostics[0];

			return D.Code + TEXT(" ") + D.WidgetName + TEXT(" ") + D.JsonPath + TEXT(" ") + D.Message;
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
				Error = TEXT("请选择 UIBlueprintLayouts 下现有且可读的 JSON（最大 1 MiB）。");
				return false;
			}

			return true;
		}

		bool ProjectDocument(UWidgetBlueprint& Blueprint, const FString& Original, const FString& ExpectedPackage,
			FString& Candidate, FString& Error)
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
				Error = TEXT("源布局的 asset.package_path 与预期目标不一致。关联导出的布局时请在 BindLayout 中指定目标包名。");
				return false;
			}

			return BuildCandidate(Blueprint, Document.ToSharedRef(), ETarget::Existing, Candidate, Error);
		}

		bool BuildCandidate(UWidgetBlueprint& Blueprint, const TSharedRef<FJsonObject>& Document,
			ETarget Target, FString& Candidate, FString& Error)
		{
			if (!Blueprint.WidgetTree || !Blueprint.WidgetTree->NamedSlotBindings.IsEmpty())
			{
				Error = Blueprint.GetName() + TEXT("：缺少 WidgetTree 或包含无法导出的继承 NamedSlotBindings。");
				return false;
			}

			UWidget* Root = Blueprint.WidgetTree->RootWidget.Get();

			if (!LayoutTemplate::ExportTree(*Document, Root, Error))
			{
				return false;
			}

			Candidate.Reset();
			if (!FJsonSerializer::Serialize(Document, TJsonWriterFactory<>::Create(&Candidate))
				|| FTCHARToUTF8(*Candidate).Length() > 1024 * 1024)
			{
				Error = TEXT("布局无法编码或超过 1 MiB。");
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

			return VerifyLayoutFidelity(*Root, Exported, Error);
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
		const FString Expected = TargetPackage.IsEmpty() ? Blueprint.GetOutermost()->GetName() : TargetPackage;
		FString Original;

		return WritebackFile::Read(Relative, Original, Error)
			&& WritebackFile::ProjectDocument(Blueprint, Original, Expected, Candidate, Error);
	}

	bool OverwriteBoundLayout(UWidgetBlueprint& Blueprint, const FString& Relative, FString& Error)
	{
		FString Candidate;

		if (Blueprint.GetOutermost()->IsDirty() || Relative.IsEmpty() || GetBoundLayoutSource(Blueprint) != Relative)
		{
			Error = TEXT("蓝图或来源关联已变更，请重新保存蓝图。");
			return false;
		}

		const FString Target = WritebackFile::BoundTarget(Blueprint);
		FString Original;

		if (!WritebackFile::Read(Relative, Original, Error)
			|| !WritebackFile::ProjectDocument(Blueprint, Original, Target, Candidate, Error))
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
			Error = TEXT("无法访问布局目录。");
			return false;
		}

		const auto Resolved = std::filesystem::canonical(Destination, Status);
		const auto WithinRoot = Resolved.lexically_relative(Root);
		const bool bLink = std::filesystem::is_symlink(Destination, Status);

		if (Status || bLink || WithinRoot.empty() || *WithinRoot.begin() == ".." || Files.IsReadOnly(*Full))
		{
			Error = TEXT("源文件只读、无法访问或位于布局目录之外。");
			return false;
		}

		ON_SCOPE_EXIT
		{
			Files.Delete(*Temporary, false);
		};

		if (!FFileHelper::SaveStringToFile(Candidate, *Temporary, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			Error = TEXT("无法写入临时布局文件。");
			return false;
		}

		FString Latest;

		if (Blueprint.GetOutermost()->IsDirty() || !GetBoundLayoutSource(Blueprint).Equals(Relative, ESearchCase::CaseSensitive)
			|| WritebackFile::BoundTarget(Blueprint) != Target
			|| !WritebackFile::Read(Relative, Latest, Error) || !Latest.Equals(Original, ESearchCase::CaseSensitive))
		{
			Error = TEXT("源布局刚刚发生变更或已不可读，请重新保存并确认。");
			return false;
		}

		// Same-directory rename replaces the destination atomically. Never delete the source first.
		std::filesystem::rename(WritebackFile::NativePath(Temporary), Destination, Status);
		if (Status)
		{
			Error = TEXT("无法替换源文件，请检查文件权限或占用状态。");
			return false;
		}

		return true;
	}
}
