#include "Writeback/LayoutExport.h"

#include "AutoBlueprintLog.h"
#include "AutoBlueprintText.h"
#include "AutoBlueprintEditorContext.h"
#include "Blueprint/UserWidget.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Layout/LayoutValidation.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "WidgetBlueprint.h"
#include "Writeback/LayoutWriteback.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace AutoBlueprint::LayoutExport
{
	bool ValidSize(FVector2D Size)
	{
		return Size.X >= 1 && Size.X <= 16384 && Size.Y >= 1 && Size.Y <= 16384;
	}

	bool CreateFileOnly(const FString& Full, const FString& Json, FString& Error)
	{
		const FString Directory = FPaths::GetPath(Full);
		const FString LayoutRoot = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), TEXT("UIBlueprintLayouts"));
		IFileManager& Files = IFileManager::Get();

		if (!Files.DirectoryExists(*LayoutRoot) && !Files.MakeDirectory(*LayoutRoot))
		{
			Error = Ui(TEXT("Cannot create the UIBlueprintLayouts directory."), TEXT("无法创建 UIBlueprintLayouts 目录。"));
			return false;
		}

		// Resolve existing directories before writing anything under a possible junction.
		std::error_code Status;
		const auto Project = std::filesystem::canonical(WritebackFile::NativePath(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir())), Status);

		if (Status)
		{
			Error = Ui(TEXT("Cannot resolve the project directory."), TEXT("无法解析项目目录。"));
			return false;
		}

		const auto Parent = std::filesystem::canonical(WritebackFile::NativePath(Directory), Status);
		const auto Within = Parent.lexically_relative(Project / "UIBlueprintLayouts");

		if (Status || Within.empty() || *Within.begin() == "..")
		{
			Error = Ui(TEXT("Choose an existing directory under UIBlueprintLayouts."), TEXT("请使用 UIBlueprintLayouts 下已有的目录。"));
			return false;
		}

		const FString Temp = Directory / (FGuid::NewGuid().ToString() + TEXT(".tmp"));

		ON_SCOPE_EXIT
		{
			Files.Delete(*Temp, false);
		};

		if (!FFileHelper::SaveStringToFile(Json, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
			&Files, FILEWRITE_NoReplaceExisting))
		{
			Error = Ui(TEXT("Cannot write a temporary file. Check directory permissions and free space."), TEXT("无法写入临时文件，请检查目录权限和磁盘空间。"));
			return false;
		}

		// Publish complete bytes in one create-only operation. Even a racing writer cannot be overwritten.
#if PLATFORM_WINDOWS
		const bool bCreated = ::MoveFileW(*Temp, *Full) != 0;
#else
		std::filesystem::create_hard_link(WritebackFile::NativePath(Temp), WritebackFile::NativePath(Full), Status);
		const bool bCreated = !Status;
#endif

		if (!bCreated)
		{
			Error = Status == std::errc::file_exists || Files.FileExists(*Full)
				? Ui(TEXT("This file already exists. Choose a different name."), TEXT("同名文件已存在，请换一个文件名。"))
				: Ui(TEXT("Cannot create the layout. Check permissions, filename and file system support."), TEXT("无法创建布局文件，请检查目录权限、文件名和文件系统支持。"));
			return false;
		}

		return true;
	}
}

FVector2D AutoBlueprint::CustomLayoutSize(const UWidgetBlueprint& Blueprint)
{
	const UUserWidget* Defaults = Blueprint.GeneratedClass
		? Cast<UUserWidget>(Blueprint.GeneratedClass->GetDefaultObject()) : nullptr;

	if (Defaults && (Defaults->DesignSizeMode == EDesignPreviewSizeMode::Custom
		|| Defaults->DesignSizeMode == EDesignPreviewSizeMode::CustomOnScreen)
		&& LayoutExport::ValidSize(Defaults->DesignTimeSize))
	{
		return Defaults->DesignTimeSize;
	}

	return FVector2D::ZeroVector;
}

bool AutoBlueprint::ExportNewLayout(UWidgetBlueprint& Blueprint, const FString& Relative, const FString& TargetPackage,
	FVector2D FallbackSize, FString& Error, FInstanceReport* Published)
{
	FString Code;

	Error.Reset();
	if (Published)
	{
		*Published = FInstanceReport();
	}

	ON_SCOPE_EXIT
	{
		if (!Error.IsEmpty())
		{
			UE_LOG(LogAutoBlueprint, Warning, TEXT("LAYOUT_EXPORT_FAILED %s %s %s"), *Blueprint.GetPathName(), *Relative, *Error);
		}
	};

	if (!CheckEditorContext(Code, Error))
	{
		Error = Ui(TEXT("Stop PIE or simulation and wait for the editor to be idle before exporting."), TEXT("请停止运行或模拟，等待编辑器空闲后再导出。"));
		return false;
	}

	if (!GetBoundLayoutSource(Blueprint).IsEmpty())
	{
		Error = Ui(TEXT("This Blueprint already has a layout. Save the Blueprint to update it."), TEXT("此蓝图已关联布局，请通过保存蓝图回写。"));
		return false;
	}

	if (!IsWritableLayoutPath(Relative) || !FPaths::ValidatePath(Relative)
		|| FPaths::GetCleanFilename(Relative).Len() <= 5)
	{
		Error = Ui(TEXT("Specify a new .json file under UIBlueprintLayouts."), TEXT("请指定 UIBlueprintLayouts 下的新 .json 文件。"));
		return false;
	}

	const FString Full = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Relative);

	if (IFileManager::Get().FileExists(*Full))
	{
		Error = Ui(TEXT("This file already exists. Choose a different name."), TEXT("同名文件已存在，请换一个文件名。"));
		return false;
	}

	if (TargetPackage.Len() >= NAME_SIZE)
	{
		Error = Ui(TEXT("The target package name is too long."), TEXT("目标包名过长。"));
		return false;
	}

	const FVector2D Custom = CustomLayoutSize(Blueprint);
	const FVector2D Size = Custom.IsZero() ? FallbackSize : Custom;

	if (!LayoutExport::ValidSize(Size))
	{
		Error = Ui(TEXT("Enter design dimensions between 1 and 16384."), TEXT("请填写设计宽高，每项范围为 1 到 16384。"));
		return false;
	}

	const TSharedRef<FJsonObject> Document = MakeShared<FJsonObject>();
	const TSharedRef<FJsonObject> Asset = MakeShared<FJsonObject>();
	const TSharedRef<FJsonObject> Design = MakeShared<FJsonObject>();
	FString Candidate;

	Asset->SetStringField(TEXT("package_path"), TargetPackage);
	Design->SetNumberField(TEXT("width"), Size.X);
	Design->SetNumberField(TEXT("height"), Size.Y);
	Document->SetNumberField(TEXT("schema_version"), 1);
	Document->SetObjectField(TEXT("asset"), Asset);
	Document->SetObjectField(TEXT("design"), Design);

	FInstanceReport Report;

	if (!WritebackFile::BuildCandidate(Blueprint, Document, WritebackFile::ETarget::CreateOnly, Candidate, Error, Report)
		|| !LayoutExport::CreateFileOnly(Full, Candidate, Error))
	{
		return false;
	}

	Report.Published(Blueprint.GetPathName(), Relative);

	if (Published)
	{
		*Published = MoveTemp(Report);
	}

	return true;
}
