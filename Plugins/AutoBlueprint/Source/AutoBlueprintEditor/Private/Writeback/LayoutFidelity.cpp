#include "Writeback/LayoutFidelity.h"

#include "Widgets/AppearanceValues.h"
#include "AutoBlueprintText.h"
#include "Writeback/LayoutDiagnosticText.h"
#include "Assets/ResolvedResources.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/UserWidget.h"
#include "Components/PanelWidget.h"
#include "Components/PanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/WrapBox.h"
#include "Layout/LayoutSpec.h"
#include "UObject/UnrealType.h"
#include "UObject/TextProperty.h"
#include "Styling/SlateTypes.h"
#include "Widgets/WidgetTreeBuilder.h"

namespace AutoBlueprint::Fidelity
{
	// Disabled overrides retain old numeric values in the Designer. Only the enable bit matters.
	bool IsInactive(const UObject& Source, FName Name)
	{
		if (const USizeBox* Box = Cast<USizeBox>(&Source))
		{
			PRAGMA_DISABLE_DEPRECATION_WARNINGS
			return (Name == TEXT("WidthOverride") && !Box->bOverride_WidthOverride)
				|| (Name == TEXT("HeightOverride") && !Box->bOverride_HeightOverride);
			PRAGMA_ENABLE_DEPRECATION_WARNINGS
		}

		const UWrapBox* Wrap = Cast<UWrapBox>(&Source);

		return Wrap && Name == TEXT("WrapSize") && !Wrap->UseExplicitWrapSize();
	}

	template <typename T>
	FString PropertyPath(const FProperty& Field, const T* Source, const T* Copy)
	{
		const FStructProperty* Struct = CastField<FStructProperty>(&Field);

		if (Struct)
		{
			const void* A = Struct->ContainerPtrToValuePtr<void>(Source);
			const void* B = Struct->ContainerPtrToValuePtr<void>(Copy);

			for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It)
			{
				if (!It->Identical_InContainer(A, B))
				{
					return Field.GetName() + TEXT(".") + PropertyPath(**It, A, B);
				}
			}
		}

		return Field.GetName();
	}

	bool Compare(const UObject& Source, const UObject& Copy, const FString& Path, FString& Error, const FInstanceReport& Report)
	{
		if (Source.GetClass() != Copy.GetClass())
		{
			Error = Path + Ui(TEXT(" - Type differs on regeneration."), TEXT("：重新生成时类型不一致。"));
			return false;
		}

		for (TFieldIterator<FProperty> It(Source.GetClass()); It; ++It)
		{
			const FName Name = It->GetFName();

			if (!It->HasAnyPropertyFlags(CPF_Edit) || It->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated)
				|| (Source.IsA<UUserWidget>() && Report.IsSkipped(Source.GetFName(), Name))
				|| Name == TEXT("Slot") || IsInactive(Source, Name))
			{
				continue;
			}

			bool bSame = It->Identical_InContainer(&Source, &Copy);

			if (const FTextProperty* Text = CastField<FTextProperty>(*It))
			{
				bSame = Appearance::SameText(*Text->ContainerPtrToValuePtr<FText>(&Source), *Text->ContainerPtrToValuePtr<FText>(&Copy));
			}
			else if (const FStructProperty* Struct = CastField<FStructProperty>(*It))
			{
				if (Struct->Struct == FSlateBrush::StaticStruct())
				{
					bSame &= Appearance::SameBrush(*Struct->ContainerPtrToValuePtr<FSlateBrush>(&Source),
						*Struct->ContainerPtrToValuePtr<FSlateBrush>(&Copy));
				}
				else if (Struct->Struct == FButtonStyle::StaticStruct())
				{
					const auto& A = *Struct->ContainerPtrToValuePtr<FButtonStyle>(&Source);
					const auto& B = *Struct->ContainerPtrToValuePtr<FButtonStyle>(&Copy);

					bSame &= Appearance::SameBrush(A.Normal, B.Normal) && Appearance::SameBrush(A.Hovered, B.Hovered)
						&& Appearance::SameBrush(A.Pressed, B.Pressed) && Appearance::SameBrush(A.Disabled, B.Disabled);
				}
				else if (Struct->Struct == FTableViewStyle::StaticStruct())
				{
					bSame &= Appearance::SameBrush(Struct->ContainerPtrToValuePtr<FTableViewStyle>(&Source)->BackgroundBrush,
						Struct->ContainerPtrToValuePtr<FTableViewStyle>(&Copy)->BackgroundBrush);
				}
			}

			if (!bSame)
			{
				Error = Path + Ui(TEXT(" - The layout cannot reproduce property "), TEXT("：布局协议无法还原属性 ")) + PropertyPath(**It, &Source, &Copy);
				return false;
			}
		}

		return true;
	}

	UWidget* ChildAt(UWidget& Parent, const FLayoutNode& Child, int32 Index)
	{
		if (UUserWidget* Host = Cast<UUserWidget>(&Parent))
		{
			return Host->GetContentForSlot(FName(*Child.Slot.Fields.FindChecked(TEXT("name"))->String));
		}

		UPanelWidget* Panel = Cast<UPanelWidget>(&Parent);

		return Panel ? Panel->GetChildAt(Index) : nullptr;
	}

	bool CompareNode(UWidget* Source, UWidget* Copy, const FLayoutNode& Node, const FString& Path, FString& Error, const FInstanceReport& Report)
	{
		if (!Source || !Copy || Source->GetFName() != Copy->GetFName() || Source->bIsVariable != Copy->bIsVariable)
		{
			Error = Path + Ui(TEXT(" - Cannot reproduce widget name, structure or variable flag."), TEXT("：无法还原控件名称、结构或变量标记。"));
			return false;
		}

		if (!Compare(*Source, *Copy, Path, Error, Report))
		{
			return false;
		}

		if ((Source->Slot == nullptr) != (Copy->Slot == nullptr))
		{
			Error = Path + Ui(TEXT(" - Cannot reproduce the slot."), TEXT("：无法还原 Slot。"));
			return false;
		}

		if (Source->Slot && !Compare(*Source->Slot, *Copy->Slot, Path + TEXT(".Slot"), Error, Report))
		{
			return false;
		}

		for (int32 Index = 0; Index < Node.Children.Num(); ++Index)
		{
			const FLayoutNode& Child = Node.Children[Index];

			if (!CompareNode(ChildAt(*Source, Child, Index), ChildAt(*Copy, Child, Index), Child,
				Path + TEXT("/") + Child.Name.ToString(), Error, Report))
			{
				return false;
			}
		}

		return true;
	}
}

bool AutoBlueprint::VerifyLayoutFidelity(UWidget& Source, const FLayoutSpec& Layout, FString& Error, const FInstanceReport& Report)
{
	FResolvedResources Resources;
	FAutoBlueprintGenerationResult Result;
	TStrongObjectPtr<UWidgetTree> Tree(NewObject<UWidgetTree>(GetTransientPackage(), NAME_None, RF_Transient));

	// Validation allows only object_path references here. No package creation, imports or compilation.
	if (!ValidateLayoutBuildCapabilities(Layout, Result.Diagnostics)
		|| !Resources.Resolve(Layout, Result, false)
		|| !PopulateLayoutTree(*Tree.Get(), Layout, Resources, Result.Diagnostics))
	{
		if (Result.Diagnostics.IsEmpty())
		{
			Error = Ui(TEXT("Cannot resolve layout resources."), TEXT("无法解析布局资源。"));
			return false;
		}

		const FAutoBlueprintDiagnostic& Diagnostic = Result.Diagnostics[0];

		Error = LayoutDiagnosticText(Diagnostic);
		return false;
	}

	return Fidelity::CompareNode(&Source, Tree->RootWidget, Layout.Root, Source.GetName(), Error, Report);
}
