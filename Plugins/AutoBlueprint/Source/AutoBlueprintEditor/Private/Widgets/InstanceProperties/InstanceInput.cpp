#include "Widgets/InstanceProperties/InstanceProperties.h"

#include "Widgets/AppearanceValues.h"
#include "Widgets/InstanceProperties/PropertyTypes.h"
#include "Assets/ResolvedResources.h"
#include "Assets/ResourceType.h"
#include "Blueprint/UserWidget.h"
#include "Layout/LayoutSpec.h"
#include "AutoBlueprintText.h"
#include "Layout/Margin.h"
#include "UObject/EnumProperty.h"
#include "UObject/UnrealType.h"

namespace AutoBlueprint::InstanceProperties
{
	static bool Decimal(const FString& Text, int64& Out)
	{
		const bool Negative = Text.StartsWith(TEXT("-"));
		const int32 Start = Negative ? 1 : 0;
		const uint64 Limit = uint64(MAX_int64) + (Negative ? 1u : 0u);
		uint64 Magnitude = 0;

		if (Text.Len() <= Start)
		{
			return false;
		}

		for (int32 Index = Start; Index < Text.Len(); ++Index)
		{
			const uint32 Digit = Text[Index] - TEXT('0');

			if (Digit > 9 || Magnitude > (Limit - Digit) / 10)
			{
				return false;
			}

			Magnitude = Magnitude * 10 + Digit;
		}

		Out = Magnitude > uint64(MAX_int64) ? MIN_int64 : (Negative ? -int64(Magnitude) : int64(Magnitude));
		return true;
	}

	template<class T>
	static bool Store(void* Destination, const T& Value)
	{
		if (Destination)
		{
			*static_cast<T*>(Destination) = Value;
		}

		return true;
	}

	static bool ProcessAggregate(EKind Kind, const FLayoutValue& Value, void* Destination)
	{
		const int32 Count = Kind == EKind::Vector2D ? 2 : 4;
		double V[4] = {};

		if (Value.Kind != ELayoutValueKind::Array || Value.Elements.Num() != Count)
		{
			return false;
		}

		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FLayoutValue& Item = Value.Elements[Index];
			const double N = Item.Number;

			if (Item.Kind != ELayoutValueKind::Number || !FMath::IsFinite(N)
				|| (Kind != EKind::Vector2D && FMath::Abs(N) > MAX_flt)
				|| (Kind == EKind::Color && (N < 0 || N > 255 || FMath::FloorToDouble(N) != N)))
			{
				return false;
			}

			V[Index] = N;
		}

		switch (Kind)
		{
		case EKind::Vector2D:
			return Store(Destination, FVector2D(V[0], V[1]));
		case EKind::Margin:
			return Store(Destination, FMargin(float(V[0]), float(V[1]), float(V[2]), float(V[3])));
		case EKind::Color:
			return Store(Destination, FColor(uint8(V[0]), uint8(V[1]), uint8(V[2]), uint8(V[3])));
		case EKind::LinearColor:
			return Store(Destination, FLinearColor(float(V[0]), float(V[1]), float(V[2]), float(V[3])));
		default:
			return false;
		}
	}

	static bool ProcessEnum(const FProperty& Field, const FString& Name, void* Destination)
	{
		const UEnum& Enum = *EnumOf(Field);

		for (int32 Index = 0; Index < Enum.NumEnums(); ++Index)
		{
			if (!Selectable(Enum, Index) || !Enum.GetNameStringByIndex(Index).Equals(Name, ESearchCase::CaseSensitive))
			{
				continue;
			}

			if (Destination)
			{
				const FEnumProperty* Strong = CastField<FEnumProperty>(&Field);
				const FNumericProperty* Number = Strong ? Strong->GetUnderlyingProperty() : CastFieldChecked<FNumericProperty>(&Field);

				Number->SetIntPropertyValue(Destination, Enum.GetValueByIndex(Index));
			}

			return true;
		}

		return false;
	}

	// When Widget is nullptr, only validate the property values.
	// Otherwise, validate and apply them to the widget template.
	struct FInput
	{
		const TMap<FString, FString>* Aliases;
		const FResolvedResources* Resources;
		UUserWidget* Widget;

		bool ProcessAsset(const FProperty& Field, const FLayoutValue& Value, void* Destination) const
		{
			const FObjectProperty* Object = CastFieldChecked<FObjectProperty>(&Field);
			UObject* Asset = nullptr;

			if (Value.Kind != ELayoutValueKind::Null)
			{
				const auto* Reference = Value.Fields.Find(TEXT("resource"));

				if (!Reference || Value.Fields.Num() != 1 || (*Reference)->Kind != ELayoutValueKind::String)
				{
					return false;
				}

				const FString& Alias = (*Reference)->String;

				if (Aliases)
				{
					const FString* Type = Aliases->Find(Alias);

					return Type && AcceptsAsset(Field, *Type);
				}

				Asset = Resources->GetAsset(Alias);

				if (!Asset || !Asset->IsA(Object->PropertyClass) || !AcceptsAsset(Field, ResourceType(*Asset)))
				{
					return false;
				}
			}

			if (Destination)
			{
				Object->SetObjectPropertyValue(Destination, Asset);
			}

			return true;
		}

		bool ProcessProperty(const FProperty& Field, const FLayoutValue& Value) const
		{
			void* Destination = Widget ? Field.ContainerPtrToValuePtr<void>(Widget) : nullptr;
			const EKind Kind = KindOf(Field);
			const bool bNumber = Value.Kind == ELayoutValueKind::Number && FMath::IsFinite(Value.Number);
			const bool bString = Value.Kind == ELayoutValueKind::String;

			switch (Kind)
			{
			case EKind::Boolean:
				if (Destination && Value.Kind == ELayoutValueKind::Boolean)
				{
					CastFieldChecked<FBoolProperty>(&Field)->SetPropertyValue(Destination, Value.bBoolean);
				}

				return Value.Kind == ELayoutValueKind::Boolean;
			case EKind::Int32:
				return bNumber && Value.Number >= MIN_int32 && Value.Number <= MAX_int32
					&& FMath::FloorToDouble(Value.Number) == Value.Number && Store(Destination, int32(Value.Number));
			case EKind::Int64:
			{
				int64 Parsed = 0;

				return bString && Decimal(Value.String, Parsed) && Store(Destination, Parsed);
			}
			case EKind::Float:
				return bNumber && FMath::Abs(Value.Number) <= MAX_flt && Store(Destination, float(Value.Number));
			case EKind::Double:
				return bNumber && Store(Destination, Value.Number);
			case EKind::String:
				return bString && Store(Destination, Value.String);
			case EKind::Name:
				return bString && Value.String.Len() < NAME_SIZE && (!Destination || Store(Destination, FName(*Value.String)));
			case EKind::Enum:
				return bString && ProcessEnum(Field, Value.String, Destination);
			case EKind::Text:
				return Appearance::IsText(Value) && (!Destination || Store(Destination, Appearance::ReadText(Value, *Resources, Widget->GetOutermost())));
			case EKind::Brush:
				return Appearance::IsBrush(Value) && (!Destination || Store(Destination,
					Appearance::ReadBrush(Value, *Resources, *static_cast<const FSlateBrush*>(Destination), true)));
			case EKind::Asset:
				return ProcessAsset(Field, Value, Destination);
			default:
				return ProcessAggregate(Kind, Value, Destination);
			}
		}

		bool Process(const FLayoutNode& Node, UClass& Class, TArray<FAutoBlueprintDiagnostic>& Diagnostics) const
		{
			const int32 Initial = Diagnostics.Num();

			for (const auto& Pair : Node.InstanceProperties.Fields)
			{
				const FProperty* Field = Pair.Key.Len() < NAME_SIZE
					? FindFProperty<FProperty>(&Class, FName(*Pair.Key, FNAME_Find)) : nullptr;
				const TCHAR* Code = nullptr;
				FString Message;

				if (!Field || !Field->GetName().Equals(Pair.Key, ESearchCase::CaseSensitive))
				{
					Code = TEXT("UNKNOWN_INSTANCE_PROPERTY");
					Message = Ui(TEXT("Unknown property. Use the exact reflected property name."), TEXT("找不到该属性，请使用反射中的准确名称。"));
				}
				else if (!CanBeExposed(*Field) || KindOf(*Field) == EKind::Unsupported)
				{
					Code = TEXT("UNASSIGNABLE_INSTANCE_PROPERTY");
					Message = Ui(TEXT("Property is not instance editable or has an unsupported type."), TEXT("属性不可编辑或不支持赋值。"));
				}
				else if (!ProcessProperty(*Field, *Pair.Value))
				{
					Code = TEXT("INVALID_INSTANCE_VALUE");
					Message = Ui(TEXT("Invalid type, range, enum name or resource for "), TEXT("类型、范围、枚举名或资源引用不合法，预期 ")) + Field->GetCPPType();
				}

				if (Code)
				{
					if (Diagnostics.Num() >= 64)
					{
						return false;
					}

					FAutoBlueprintDiagnostic& D = Diagnostics.AddDefaulted_GetRef();

					D.Code = Code;
					D.WidgetName = Node.Name.ToString();
					D.JsonPath = Node.JsonPath + TEXT(".instance_properties.") + Pair.Key;
					D.Message = Message;
					D.AssetPath = Node.ClassPath;
				}
			}

			return Diagnostics.Num() == Initial;
		}
	};

	void Validate(const FLayoutNode& Node, const TMap<FString, FString>& Aliases, FAutoBlueprintValidationResult& Result)
	{
		if (!Node.ClassPath.IsEmpty() && Node.ReferencedClass.IsValid())
		{
			FInput{&Aliases, nullptr, nullptr}.Process(Node, *Node.ReferencedClass.Get(), Result.Diagnostics);
		}

		for (const FLayoutNode& Child : Node.Children)
		{
			Validate(Child, Aliases, Result);
		}
	}

	bool Apply(UUserWidget& Widget, const FLayoutNode& Node, const FResolvedResources& Resources,
		TArray<FAutoBlueprintDiagnostic>& Diagnostics)
	{
		return FInput{nullptr, &Resources, &Widget}.Process(Node, *Widget.GetClass(), Diagnostics);
	}
}
