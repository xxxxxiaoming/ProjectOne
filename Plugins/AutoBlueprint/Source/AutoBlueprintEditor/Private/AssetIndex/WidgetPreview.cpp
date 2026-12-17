#include "AssetIndex/WidgetIndex.h"

#include "AutoBlueprintEditorContext.h"
#include "AutoBlueprintLog.h"
#include "AutoBlueprintText.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Components/DynamicEntryBox.h"
#include "Components/ListViewBase.h"
#include "Dom/JsonObject.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Extensions/WidgetBlueprintGeneratedClassExtension.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "PreviewScene.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "TextureResource.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UnLuaModule.h"
#include "WidgetBlueprint.h"
#include "Writeback/LayoutExport.h"

namespace AutoBlueprint::AssetIndex
{
	// Custom native widgets can run arbitrary initialization even in Designer mode.
	// Dynamic entry containers can construct additional classes not present in the tree.
	static bool CanPreview(UClass* Class, TSet<const UClass*>& Visited)
	{
		if (!Class || Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
		{
			return false;
		}

		if (Visited.Contains(Class))
		{
			return true;
		}

		Visited.Add(Class);

		for (UClass* Current = Class; Current; Current = Current->GetSuperClass())
		{
			if (Current == UUserWidget::StaticClass())
			{
				return true;
			}

			const UWidgetBlueprintGeneratedClass* Generated = Cast<UWidgetBlueprintGeneratedClass>(Current);

			if (!Generated || Generated->GetOutermost()->IsDirty() || !Generated->Bindings.IsEmpty()
				|| Current->FindFunctionByName(TEXT("OnPaint"), EIncludeSuperFlag::ExcludeSuper))
			{
				return false;
			}

			bool bSafe = true;

			// Class extensions may initialize runtime data sources even on a transient instance.
			Generated->ForEachExtension([&bSafe](UWidgetBlueprintGeneratedClassExtension*)
			{
				bSafe = false;
			}, false);

			if (const UWidgetTree* Tree = Generated->GetWidgetTreeArchetype())
			{
				Tree->ForEachWidget([&](UWidget* Child)
				{
					if (!Child || Child->IsA<UListViewBase>() || Child->IsA<UDynamicEntryBox>())
					{
						bSafe = false;
					}
					else if (Child->IsA<UUserWidget>())
					{
						bSafe &= CanPreview(Child->GetClass(), Visited);
					}
					else if (Child->GetClass()->GetOutermost()->GetName() != TEXT("/Script/UMG"))
					{
						bSafe = false;
					}
				});
			}

			if (!bSafe)
			{
				return false;
			}
		}

		return false;
	}

	static bool RenderComponent(UWidgetBlueprint& Blueprint, FIntPoint& Extent, TArray<FColor>& Pixels)
	{
		FString Code;
		FString Error;
		TSet<const UClass*> Visited;

		if (IsEngineExitRequested() || !FApp::CanEverRender() || !FSlateApplication::IsInitialized()
			|| !CheckEditorContext(Code, Error) || IUnLuaModule::Get().IsActive()
			|| (Blueprint.Status != BS_UpToDate && Blueprint.Status != BS_UpToDateWithWarnings)
			|| Blueprint.HasCircularReferences().HasError() || !CanPreview(Blueprint.GeneratedClass, Visited))
		{
			return false;
		}

		FPreviewScene Scene(FPreviewScene::ConstructionValues().SetCreatePhysicsScene(false)
			.SetCreateDefaultLighting(false).SetTransactional(false).AllowAudioPlayback(false));
		TStrongObjectPtr<UUserWidget> Instance(NewObject<UUserWidget>(Scene.GetWorld(), Blueprint.GeneratedClass, NAME_None, RF_Transient));

		// Set flags before Initialize so nested widgets inherit design time. Never request ExecutePreConstruct.
		Instance->SetDesignerFlags(EWidgetDesignFlags::Designing);

		if (!Instance->Initialize() || !Instance->GetRootWidget())
		{
			return false;
		}

		Instance->SetDesignerFlags(EWidgetDesignFlags::Designing);

		ON_SCOPE_EXIT
		{
			Instance->ReleaseSlateResources(true);
		};

		const TSharedRef<SWidget> Slate = Instance->TakeWidget();
		FVector2D Size = CustomLayoutSize(Blueprint);

		if (Size.IsZero())
		{
			Slate->SlatePrepass(1.0f);
			Size = Slate->GetDesiredSize();
		}

		if (Size.ContainsNaN() || Size.X <= 0 || Size.Y <= 0)
		{
			return false;
		}

		const double Scale = FMath::Min(1.0, 2048.0 / Size.GetMax());

		Extent = FIntPoint(FMath::CeilToInt32(Size.X * Scale), FMath::CeilToInt32(Size.Y * Scale));

		const FVector2D DrawSize(Extent.X, Extent.Y);
		FWidgetRenderer Renderer(true, true);
		TStrongObjectPtr<UTextureRenderTarget2D> Target(FWidgetRenderer::CreateTargetFor(DrawSize, TF_Bilinear, true));

		if (!Target.IsValid() || !Target->GameThread_GetRenderTargetResource())
		{
			return false;
		}

		Renderer.DrawWidget(Target.Get(), Slate, static_cast<float>(Scale), DrawSize, 0.0f);
		FlushRenderingCommands();

		return Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels)
			&& Pixels.Num() == Extent.X * Extent.Y;
	}

	static bool PublishPreview(const FString& File, FIntPoint Extent, const TArray<FColor>& Pixels)
	{
		IFileManager& Files = IFileManager::Get();
		IImageWrapperModule& Images = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const auto Image = Images.CreateImageWrapper(EImageFormat::PNG);
		const FString Directory = FPaths::GetPath(File);
		TArray<uint8> Previous;

		if (!Image.IsValid() || (Files.FileExists(*File) && !FFileHelper::LoadFileToArray(Previous, *File)))
		{
			return false;
		}

		if (!Previous.IsEmpty())
		{
			const auto Existing = Images.CreateImageWrapper(EImageFormat::PNG);
			TArray64<uint8> Raw;

			if (Existing.IsValid() && Existing->SetCompressed(Previous.GetData(), Previous.Num())
				&& Existing->GetWidth() == Extent.X && Existing->GetHeight() == Extent.Y
				&& Existing->GetRaw(ERGBFormat::BGRA, 8, Raw) && Raw.Num() == Pixels.Num() * static_cast<int64>(sizeof(FColor))
				&& FMemory::Memcmp(Raw.GetData(), Pixels.GetData(), Raw.Num()) == 0)
			{
				return true;
			}
		}

		if ((!Files.DirectoryExists(*Directory) && !Files.MakeDirectory(*Directory, true))
			|| !Image->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), Extent.X, Extent.Y, ERGBFormat::BGRA, 8))
		{
			return false;
		}

		const TArray64<uint8>& PNG = Image->GetCompressed();
		const FString Temp = Directory / (FGuid::NewGuid().ToString() + TEXT(".tmp"));

		ON_SCOPE_EXIT
		{
			Files.Delete(*Temp, false);
		};

		TArray<uint8> Current;

		if (PNG.IsEmpty() || !FFileHelper::SaveArrayToFile(PNG, *Temp, &Files, FILEWRITE_NoReplaceExisting)
			|| (Files.FileExists(*File) && (Files.IsReadOnly(*File) || !FFileHelper::LoadFileToArray(Current, *File)))
			|| Current != Previous)
		{
			return false;
		}

		std::error_code Status;

		std::filesystem::rename(WritebackFile::NativePath(Temp), WritebackFile::NativePath(File), Status);
		return !Status;
	}

	bool RenderPreviewFile(UWidgetBlueprint& Blueprint, const FString& File)
	{
		FIntPoint Extent;
		TArray<FColor> Pixels;

		return RenderComponent(Blueprint, Extent, Pixels) && PublishPreview(File, Extent, Pixels);
	}

	bool RefreshPreview(UWidgetBlueprint& Blueprint, FIndexRecord& Record)
	{
		const FString Path = Blueprint.GetPathName();
		const FString Relative = PreviewPath(Path);
		const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Relative);

		if (!Record.bReusable || !Record.WidgetProperties || !Path.StartsWith(TEXT("/Game/"))
			|| Record.WidgetProperties->GetStringField(TEXT("class_path")) != Path + TEXT("_C")
			|| !RenderPreviewFile(Blueprint, File))
		{
			UE_LOG(LogAutoBlueprint, Warning, TEXT("%s %s"), *Path, Ui(
				TEXT("Preview unavailable. Check compilation, Designer safety, rendering and file access. Existing preview retained."),
				TEXT("无法更新预览图，请检查编译、设计时安全性、渲染和文件权限。保留已有预览。")));
			return false;
		}

		Record.WidgetProperties->SetStringField(TEXT("preview_file"), Relative);
		return true;
	}

	void FillMissingPreviews(const TArray<FString>& Paths, FRecords& Updated)
	{
		for (const FString& Path : Paths)
		{
			UWidgetBlueprint* Blueprint = LoadObject<UWidgetBlueprint>(nullptr, *Path, nullptr, LOAD_NoRedirects | LOAD_NoWarn);

			if (Blueprint && Blueprint->GetPathName() == Path && !Blueprint->GetOutermost()->IsDirty())
			{
				RefreshPreview(*Blueprint, Updated.FindChecked(Path));
			}
		}
	}
}
