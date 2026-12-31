#include "Widgets/InstanceProperties/PropertyTypes.h"

#include "Widgets/InstanceProperties/InstanceProperties.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Widget.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "Layout/Margin.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "UObject/EnumProperty.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "WidgetBlueprint.h"
#include "Styling/SlateBrush.h"
#include "UObject/TextProperty.h"

namespace AutoBlueprint::InstanceProperties
{
	bool IsProjectType(const UStruct& Owner)
	{
		const FString Package = Owner.GetOutermost()->GetName();

		if (!Package.StartsWith(TEXT("/Script/")))
		{
			return Package.StartsWith(TEXT("/Game/"));
		}

		const FName Module(*FPackageName::GetShortName(Package));
		const FString Binary = FModuleManager::Get().GetModuleFilename(Module);

		return !Binary.IsEmpty() && FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(Binary),
			FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));
	}

	bool CanBeExposed(const FProperty& Field)
	{
		const UClass* Owner = Field.GetOwnerClass();

		if (!Owner || !Field.HasAnyPropertyFlags(CPF_Edit)
			|| Field.HasAnyPropertyFlags(CPF_DisableEditOnInstance | CPF_EditConst | CPF_BlueprintReadOnly
				| CPF_Transient | CPF_Deprecated | CPF_EditorOnly)
			|| Field.HasMetaData(TEXT("BindWidget")) || Field.HasMetaData(TEXT("BindWidgetOptional"))
			|| !IsProjectType(*Owner))
		{
			return false;
		}

		// Widget references can inherit instancing from UVisual even for public fields.
		if (Field.HasAnyPropertyFlags(CPF_InstancedReference))
		{
			const FObjectProperty* Reference = CastField<FObjectProperty>(&Field);

			if (!Reference || !Reference->PropertyClass->IsChildOf(UWidget::StaticClass()))
			{
				return false;
			}
		}

		// Generated designer members and explicit widget references share the same property class.
		const UWidgetBlueprint* Blueprint = Cast<UWidgetBlueprint>(Owner->ClassGeneratedBy);
		const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(&Field);

		return !Object || !Blueprint || !Blueprint->WidgetTree
			|| !Blueprint->WidgetTree->FindWidget(Field.GetFName());
	}

	const UEnum* EnumOf(const FProperty& Field)
	{
		if (const FEnumProperty* Enum = CastField<FEnumProperty>(&Field))
		{
			return Enum->GetEnum();
		}

		const FByteProperty* Byte = CastField<FByteProperty>(&Field);

		return Byte ? Byte->GetIntPropertyEnum() : nullptr;
	}

	bool Selectable(const UEnum& Enum, int32 Index)
	{
		return Index >= 0 && Index < Enum.NumEnums() && !Enum.HasMetaData(TEXT("Hidden"), Index)
			&& !Enum.HasMetaData(TEXT("Spacer"), Index)
			&& !(Index == Enum.NumEnums() - 1 && Enum.ContainsExistingMax());
	}

	bool AcceptsAsset(const FProperty& Field, const FString& Type)
	{
		const FObjectProperty* Object = CastField<FObjectProperty>(&Field);

		if (!Object)
		{
			return false;
		}

		const UClass* Class = Object->PropertyClass;

		if (Type == TEXT("Texture2D"))
		{
			return Class == UTexture2D::StaticClass() || Class == UTexture::StaticClass();
		}

		if (Type == TEXT("Material") || Type == TEXT("MaterialInstanceConstant"))
		{
			const UClass* Actual = Type == TEXT("Material") ? UMaterial::StaticClass() : UMaterialInstanceConstant::StaticClass();

			return Class->IsChildOf(UMaterialInterface::StaticClass()) && Actual->IsChildOf(Class);
		}

		return false;
	}

	EKind KindOf(const FProperty& Field)
	{
		if (Field.ArrayDim != 1)
		{
			return EKind::Unsupported;
		}

		if (EnumOf(Field))
		{
			return EKind::Enum;
		}

		if (Field.IsA<FBoolProperty>())
		{
			return EKind::Boolean;
		}

		if (Field.IsA<FIntProperty>())
		{
			return EKind::Int32;
		}

		if (Field.IsA<FInt64Property>())
		{
			return EKind::Int64;
		}

		if (Field.IsA<FFloatProperty>())
		{
			return EKind::Float;
		}

		if (Field.IsA<FDoubleProperty>())
		{
			return EKind::Double;
		}

		if (Field.IsA<FTextProperty>())
		{
			return EKind::Text;
		}

		if (Field.IsA<FStrProperty>())
		{
			return EKind::String;
		}

		if (Field.IsA<FNameProperty>())
		{
			return EKind::Name;
		}

		if (const FStructProperty* Struct = CastField<FStructProperty>(&Field))
		{
			if (Struct->Struct == FSlateBrush::StaticStruct())
			{
				return EKind::Brush;
			}

			if (Struct->Struct == TBaseStructure<FVector2D>::Get())
			{
				return EKind::Vector2D;
			}

			if (Struct->Struct == FMargin::StaticStruct())
			{
				return EKind::Margin;
			}

			if (Struct->Struct == TBaseStructure<FColor>::Get())
			{
				return EKind::Color;
			}

			if (Struct->Struct == TBaseStructure<FLinearColor>::Get())
			{
				return EKind::LinearColor;
			}

			return Struct->Struct ? EKind::Struct : EKind::Unsupported;
		}

		if (Field.IsA<FArrayProperty>())
		{
			return EKind::Array;
		}

		if (Field.IsA<FSetProperty>())
		{
			return EKind::Set;
		}

		if (Field.IsA<FMapProperty>())
		{
			return EKind::Map;
		}

		if (const auto* Class = CastField<FClassProperty>(&Field))
		{
			return Class->MetaClass && Field.HasAnyPropertyFlags(CPF_UObjectWrapper) ? EKind::Class : EKind::Unsupported;
		}

		if (AcceptsAsset(Field, TEXT("Texture2D")) || AcceptsAsset(Field, TEXT("Material"))
			|| AcceptsAsset(Field, TEXT("MaterialInstanceConstant")))
		{
			return EKind::Asset;
		}

		return EKind::Unsupported;
	}

	bool CanAssign(EKind Kind)
	{
		switch (Kind)
		{
		case EKind::Boolean:
		case EKind::Int32:
		case EKind::Int64:
		case EKind::Float:
		case EKind::Double:
		case EKind::String:
		case EKind::Name:
		case EKind::Enum:
		case EKind::Vector2D:
		case EKind::Margin:
		case EKind::Color:
		case EKind::LinearColor:
		case EKind::Asset:
		case EKind::Brush:
		case EKind::Text:
			return true;
		default:
			return false;
		}
	}

	void CollectEnumValues(const FProperty& Field, FJsonObject& Description)
	{
		const UEnum& Enum = *EnumOf(Field);
		TArray<TSharedPtr<FJsonValue>> Values;

		for (int32 Index = 0; Index < Enum.NumEnums(); ++Index)
		{
			if (!Selectable(Enum, Index))
			{
				continue;
			}

			const auto Pair = MakeShared<FJsonObject>();
			const FString Name = Enum.GetNameStringByIndex(Index);
			const FText Display = Enum.GetDisplayNameTextByIndex(Index);
			const FString* Source = FTextInspector::GetSourceString(Display);

			Pair->SetStringField(TEXT("name"), Name);
			Pair->SetStringField(TEXT("display_name"), Source ? *Source : Name);
			Values.Add(MakeShared<FJsonValueObject>(Pair));
		}

		Description.SetArrayField(TEXT("enum_values"), Values);
	}
}
