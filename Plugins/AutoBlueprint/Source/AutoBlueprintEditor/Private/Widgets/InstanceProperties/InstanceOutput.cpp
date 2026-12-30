#include "Widgets/InstanceProperties/InstanceProperties.h"

#include "Widgets/AppearanceValues.h"
#include "Widgets/InstanceProperties/PropertyTypes.h"
#include "Assets/ResourceType.h"
#include "AutoBlueprintLog.h"
#include "AutoBlueprintText.h"
#include "Blueprint/UserWidget.h"
#include "Dom/JsonObject.h"
#include "Layout/Margin.h"
#include "Misc/PackageName.h"
#include "UObject/EnumProperty.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "Writeback/WidgetAppearance.h"

#include <initializer_list>

namespace AutoBlueprint
{
	bool FInstanceReport::IsSkipped(FName Widget, FName Field) const
	{
		const TSet<FName>* Names = Skipped.Find(Widget);

		return Names && Names->Contains(Field);
	}

	void FInstanceReport::Published(const FString& Blueprint, const FString& File) const
	{
		for (const FString& Warning : Warnings)
		{
			UE_LOG(LogAutoBlueprint, Warning, TEXT("INSTANCE_PROPERTY_SKIPPED %s %s"), *Blueprint, *Warning);
		}

		UE_LOG(LogAutoBlueprint, Log, TEXT("%s %s %s %d / %s %d"), *Blueprint, *File,
			Ui(TEXT("Instance overrides written"), TEXT("已写入实例属性")), Written,
			Ui(TEXT("Skipped"), TEXT("已跳过")), Warnings.Num());
	}

	FString FInstanceReport::Summary(const FString& File) const
	{
		return File + Ui(TEXT("\nLayout written. Restore these properties manually after regeneration:\n"),
			TEXT("\n布局已写入。以下属性未能保存到布局，重新生成后需手动恢复：\n")) + FString::Join(Warnings, TEXT("\n"));
	}
}

namespace AutoBlueprint::InstanceProperties
{
	using FEncoded = TSharedPtr<FJsonValue>;

	static FEncoded Components(std::initializer_list<double> Numbers)
	{
		TArray<FEncoded> Values;

		for (double Number : Numbers)
		{
			if (!FMath::IsFinite(Number))
			{
				return nullptr;
			}

			Values.Add(MakeShared<FJsonValueNumber>(Number));
		}

		return MakeShared<FJsonValueArray>(Values);
	}

	static FEncoded AssetValue(const FProperty& Field, const void* Address, LayoutTemplate::FResourceReferences& References)
	{
		UObject* Asset = CastFieldChecked<FObjectProperty>(&Field)->GetObjectPropertyValue(Address);

		if (!Asset)
		{
			return MakeShared<FJsonValueNull>();
		}

		const FString Type = ResourceType(*Asset);
		const FString Path = Asset->GetPathName();

		if (!AcceptsAsset(Field, Type) || !Asset->IsAsset() || !Path.StartsWith(TEXT("/Game/"))
			|| !FPackageName::DoesPackageExist(Asset->GetOutermost()->GetName()))
		{
			return nullptr;
		}

		const auto Object = MakeShared<FJsonObject>();

		Object->SetStringField(TEXT("resource"), References.Reference(Path, Type));
		return MakeShared<FJsonValueObject>(Object);
	}

	static FEncoded Encode(const FProperty& Field, const void* Address, const void* Base, EKind Kind,
		LayoutTemplate::FResourceReferences& References, FString& ColorError)
	{
		switch (Kind)
		{
		case EKind::Boolean:
			return MakeShared<FJsonValueBoolean>(CastFieldChecked<FBoolProperty>(&Field)->GetPropertyValue(Address));
		case EKind::Int32:
			return MakeShared<FJsonValueNumber>(*static_cast<const int32*>(Address));
		case EKind::Int64:
			return MakeShared<FJsonValueString>(LexToString(*static_cast<const int64*>(Address)));
		case EKind::Float:
		case EKind::Double:
		{
			const double Number = CastFieldChecked<FNumericProperty>(&Field)->GetFloatingPointPropertyValue(Address);

			if (!FMath::IsFinite(Number))
			{
				return nullptr;
			}

			return MakeShared<FJsonValueNumber>(Number);
		}
		case EKind::String:
			return MakeShared<FJsonValueString>(*static_cast<const FString*>(Address));
		case EKind::Name:
			return MakeShared<FJsonValueString>(static_cast<const FName*>(Address)->ToString());
		case EKind::Enum:
		{
			const FEnumProperty* Strong = CastField<FEnumProperty>(&Field);
			const FNumericProperty* Number = Strong ? Strong->GetUnderlyingProperty() : CastFieldChecked<FNumericProperty>(&Field);
			const UEnum& Enum = *EnumOf(Field);
			const int32 Index = Enum.GetIndexByValue(Number->GetSignedIntPropertyValue(Address));

			if (!Selectable(Enum, Index))
			{
				return nullptr;
			}

			return MakeShared<FJsonValueString>(Enum.GetNameStringByIndex(Index));
		}
		case EKind::Vector2D:
		{
			const auto& V = *static_cast<const FVector2D*>(Address);

			return Components({V.X, V.Y});
		}
		case EKind::Margin:
		{
			const auto& V = *static_cast<const FMargin*>(Address);

			return Components({V.Left, V.Top, V.Right, V.Bottom});
		}
		case EKind::Color:
		{
			const auto& V = *static_cast<const FColor*>(Address);

			return Components({double(V.R), double(V.G), double(V.B), double(V.A)});
		}
		case EKind::LinearColor:
		{
			const auto& V = *static_cast<const FLinearColor*>(Address);

			return Components({V.R, V.G, V.B, V.A});
		}
		case EKind::Text:
			return Appearance::WriteText(*static_cast<const FText*>(Address), References);
		case EKind::Brush:
			return Appearance::WriteBrush(*static_cast<const FSlateBrush*>(Address), static_cast<const FSlateBrush*>(Base), References, &ColorError);
		case EKind::Asset:
			return AssetValue(Field, Address, References);
		default:
			return nullptr;
		}
	}

	FEncoded IndexDefault(const FProperty& Field, const void* Address)
	{
		LayoutTemplate::FResourceReferences References;
		FString Error;
		const auto Value = Encode(Field, Address, nullptr, KindOf(Field), References, Error);

		return References.Aliases.IsEmpty() && Error.IsEmpty() ? Value : nullptr;
	}

	bool Write(UUserWidget& Widget, FJsonObject& Node, LayoutTemplate::FResourceReferences& References,
		FInstanceReport& Report, FString& Error)
	{
		const UObject* Defaults = Widget.GetClass()->GetDefaultObject();
		const auto Values = MakeShared<FJsonObject>();

		for (TFieldIterator<FProperty> It(Widget.GetClass()); It; ++It)
		{
			const FProperty& Field = **It;

			if (!CanBeExposed(Field))
			{
				continue;
			}

			const EKind Kind = KindOf(Field);
			const void* Address = Field.ContainerPtrToValuePtr<void>(&Widget);
			const void* Base = Field.ContainerPtrToValuePtr<void>(Defaults);
			bool bDifferent = false;

			if (Kind == EKind::Text)
			{
				bDifferent = !Appearance::SameText(*static_cast<const FText*>(Address), *static_cast<const FText*>(Base));
			}
			else if (Kind == EKind::Brush)
			{
				bDifferent = !Appearance::SameBrush(*static_cast<const FSlateBrush*>(Address), *static_cast<const FSlateBrush*>(Base));
			}
			else
			{
				for (int32 Index = 0; Index < Field.ArrayDim; ++Index)
				{
					bDifferent |= !Field.Identical_InContainer(&Widget, Defaults, Index);
				}
			}

			if (!bDifferent)
			{
				continue;
			}

			const FString Path = Widget.GetName() + TEXT(".instance_properties.") + Field.GetName();

			if (Kind == EKind::Unsupported)
			{
				FString Extended;
				const FString Type = Field.GetCPPType(&Extended);

				Report.Skipped.FindOrAdd(Widget.GetFName()).Add(Field.GetFName());
				Report.Warnings.Add(Path + TEXT(" (") + Type + Extended
					+ Ui(TEXT(") - Unsupported instance property type."), TEXT(") 当前不支持此实例属性类型。")));
				continue;
			}

			FString ColorError;
			const FEncoded Value = Encode(Field, Address, Base, Kind, References, ColorError);

			if (!Value)
			{
				Error = Path + (ColorError.IsEmpty()
					? Ui(TEXT(" - Cannot encode this value."), TEXT(" 无法序列化当前属性值。")) : ColorError);
				return false;
			}

			Values->SetField(Field.GetName(), Value);
			++Report.Written;
		}

		if (!Values->Values.IsEmpty())
		{
			Node.SetObjectField(TEXT("instance_properties"), Values);
		}

		return true;
	}
}
