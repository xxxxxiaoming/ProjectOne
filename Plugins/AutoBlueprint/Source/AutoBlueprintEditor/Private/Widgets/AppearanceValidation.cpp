#include "Widgets/AppearanceValues.h"

#include "Assets/ResolvedResources.h"
#include "Assets/ResourceType.h"
#include "AutoBlueprintText.h"
#include "Internationalization/StringTable.h"
#include "Internationalization/StringTableCore.h"
#include "Internationalization/StringTableRegistry.h"
#include "Layout/LayoutSpec.h"
#include "Styling/StyleColors.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UnrealType.h"
#include "Widgets/InstanceProperties/PropertyTypes.h"

namespace AutoBlueprint::Appearance
{
	bool IsBrush(const FLayoutValue& Value)
	{
		return Value.Kind == ELayoutValueKind::Object && !IsText(Value);
	}

	struct FAppearanceCheck
	{
		const FLayoutSpec& Layout;
		TArray<FAutoBlueprintDiagnostic>& Diagnostics;
		const FResolvedResources* Loaded;

		void Error(const FLayoutNode& Node, const FString& Path, const TCHAR* Code, const FString& Message) const
		{
			if (Diagnostics.Num() >= 64)
			{
				return;
			}

			FAutoBlueprintDiagnostic& D = Diagnostics.AddDefaulted_GetRef();

			D.Code = Code;
			D.JsonPath = Path;
			D.WidgetName = Node.Name.ToString();
			D.Message = Message;
		}

		void CheckValue(const FLayoutNode& Node, const FLayoutValue& Value, const FString& Path) const
		{
			for (const auto& Pair : Value.Fields)
			{
				const FString FieldPath = Path + TEXT(".") + Pair.Key;
				const FString& Alias = Pair.Value->String;
				const bool bTable = Pair.Key == TEXT("string_table");

				if (Pair.Key == TEXT("color_table"))
				{
					const UEnum* Colors = StaticEnum<EStyleColor>();
					const int64 Index = Colors->GetValueByNameString(Alias);

					if (Index < 0 || Index >= int64(EStyleColor::MAX) || !Colors->GetNameStringByValue(Index).Equals(Alias, ESearchCase::CaseSensitive))
					{
						Error(Node, FieldPath, TEXT("INVALID_VALUE"), Ui(TEXT("Unknown Slate style color."), TEXT("未知的 Slate 样式颜色。")));
					}
				}

				if (!bTable && Pair.Key != TEXT("resource"))
				{
					CheckValue(Node, *Pair.Value, FieldPath);
					continue;
				}

				if (Pair.Value->Kind == ELayoutValueKind::Null)
				{
					continue;
				}

				const FLayoutResource* Resource = Layout.Resources.FindByPredicate([&Alias](const FLayoutResource& Item)
				{
					return Item.Alias.Equals(Alias, ESearchCase::CaseSensitive);
				});

				if (!Resource)
				{
					Error(Node, FieldPath, TEXT("MISSING_RESOURCE"), Ui(TEXT("Unknown resource alias: "), TEXT("未知资源别名：")) + Alias);
					continue;
				}

				if (Resource->ObjectPath.IsEmpty() && !bTable)
				{
					continue; // Pending image import.
				}

				UObject* Asset = Loaded ? Loaded->GetAsset(Alias)
					: Resource->ObjectPath.IsEmpty() ? nullptr : FSoftObjectPath(Resource->ObjectPath).TryLoad();

				if (bTable)
				{
					const UStringTable* Table = Cast<UStringTable>(Asset);
					FString Source;
					const FStringTableConstPtr Registered = Table
						? FStringTableRegistry::Get().FindStringTable(Table->GetStringTableId()) : nullptr;

					if (!Registered || Registered != FStringTableConstPtr(Table->GetStringTable()))
					{
						Error(Node, FieldPath, TEXT("INVALID_RESOURCE_TYPE"), Ui(TEXT("Expected a registered StringTable asset."), TEXT("需要已注册的字符串表资产。")));
					}
					else if (!Table->GetStringTable()->GetSourceString(Value.Fields.FindChecked(TEXT("key"))->String, Source))
					{
						Error(Node, Path + TEXT(".key"), TEXT("MISSING_STRING_TABLE_KEY"), Ui(TEXT("Unknown string table key."), TEXT("字符串表中没有此 Key。")));
					}
				}
				else if (!Asset || !MatchesResourceUse(ResourceType(*Asset), MaterialDomainName(*Asset), EResourceUse::Brush))
				{
					Error(Node, FieldPath, TEXT("INVALID_RESOURCE_TYPE"), Ui(TEXT("Brush requires a Texture2D or UI material."), TEXT("Brush 需要贴图或 UI 域材质。")));
				}
			}
		}

		void Visit(const FLayoutNode& Node) const
		{
			const FString Path = Node.JsonPath + TEXT(".properties");

			// SafeZone has no native brush. Never report success for a discarded style.
			if (Node.Type == TEXT("SafeZone") && Node.Properties.Fields.Contains(TEXT("brush")))
			{
				Error(Node, Path + TEXT(".brush"), TEXT("INVALID_VALUE"),
					Ui(TEXT("SafeZone cannot display a brush. Use a Border child."), TEXT("SafeZone 无法显示笔刷，请使用 Border 子控件。")));
			}

			if (Node.Properties.Fields.Contains(TEXT("background_color")) && Node.Properties.Fields.Contains(TEXT("background_brush")))
			{
				Error(Node, Path, TEXT("INVALID_VALUE"), Ui(TEXT("Choose background_color or background_brush."), TEXT("背景色与背景笔刷只能选择一个。")));
			}

			CheckValue(Node, Node.Properties, Path);

			if (Node.ReferencedClass.IsValid())
			{
				for (const auto& Pair : Node.InstanceProperties.Fields)
				{
					const FProperty* Field = FindFProperty<FProperty>(Node.ReferencedClass.Get(), FName(*Pair.Key, FNAME_Find));
					const auto Kind = Field ? InstanceProperties::KindOf(*Field) : InstanceProperties::EKind::Unsupported;

					if (Kind == InstanceProperties::EKind::Brush || Kind == InstanceProperties::EKind::Text)
					{
						CheckValue(Node, *Pair.Value, Node.JsonPath + TEXT(".instance_properties.") + Pair.Key);
					}
				}
			}

			for (const auto& Child : Node.Children)
			{
				Visit(Child);
			}
		}
	};

	bool Validate(const FLayoutSpec& Layout, TArray<FAutoBlueprintDiagnostic>& Diagnostics, const FResolvedResources* Loaded)
	{
		if (Diagnostics.IsEmpty())
		{
			FAppearanceCheck{Layout, Diagnostics, Loaded}.Visit(Layout.Root);
		}

		return Diagnostics.IsEmpty();
	}
}
