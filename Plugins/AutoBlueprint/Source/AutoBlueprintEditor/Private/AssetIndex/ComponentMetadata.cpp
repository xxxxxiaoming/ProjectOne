#include "AssetIndex/ComponentMetadata.h"

#include "AutoBlueprintText.h"
#include "Layout/LayoutSpec.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"
#include "WidgetBlueprint.h"

namespace AutoBlueprint::AssetIndex
{
	static const FName ReusableKey(TEXT("AutoBlueprint.IsReusable"));
	static const FName DescriptionKey(TEXT("AutoBlueprint.Description"));
	static const FName TagsKey(TEXT("AutoBlueprint.Tags"));

	static TArray<TSharedPtr<FJsonValue>> JsonTags(const TArray<FString>& Tags)
	{
		TArray<TSharedPtr<FJsonValue>> Values;

		for (const FString& Tag : Tags)
		{
			Values.Add(MakeShared<FJsonValueString>(Tag));
		}

		return Values;
	}

	bool ReadComponentMetadata(UWidgetBlueprint& Blueprint, FComponentMetadata& Info)
	{
		Info = FComponentMetadata();

		if (!Blueprint.GetOutermost()->HasMetaData())
		{
			return true;
		}

		UMetaData* Meta = Blueprint.GetOutermost()->GetMetaData();
		const FString& Json = Meta->GetValue(&Blueprint, TagsKey);

		Info.bReusable = Meta->GetValue(&Blueprint, ReusableKey) == TEXT("true");
		Info.Description = Meta->GetValue(&Blueprint, DescriptionKey);

		if (!Json.IsEmpty())
		{
			TArray<TSharedPtr<FJsonValue>> Values;

			if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Values))
			{
				return false;
			}

			for (const auto& Value : Values)
			{
				if (Value->Type != EJson::String)
				{
					return false;
				}

				Info.Tags.Add(Value->AsString());
			}
		}

		return true;
	}

	static void StoreField(UWidgetBlueprint& Blueprint, FName Key, const FString& Value)
	{
		UMetaData* Meta = Blueprint.GetOutermost()->GetMetaData();

		if (Value.IsEmpty())
		{
			Meta->RemoveValue(&Blueprint, Key);
		}
		else
		{
			Meta->SetValue(&Blueprint, Key, *Value);
		}

		Blueprint.MarkPackageDirty();
	}

	void SetReusable(UWidgetBlueprint& Blueprint, bool bReusable)
	{
		StoreField(Blueprint, ReusableKey, bReusable ? TEXT("true") : TEXT(""));
	}

	static void StoreTags(UWidgetBlueprint& Blueprint, const TArray<FString>& Tags)
	{
		FString Json;

		if (!Tags.IsEmpty())
		{
			FJsonSerializer::Serialize(JsonTags(Tags), TJsonWriterFactory<>::Create(&Json));
		}

		StoreField(Blueprint, TagsKey, Json);
	}

	void SetDescription(UWidgetBlueprint& Blueprint, const FString& Description, const TArray<FString>& Tags)
	{
		StoreField(Blueprint, DescriptionKey, Description);
		StoreTags(Blueprint, Tags);
	}

	void ApplyLayoutMetadata(UWidgetBlueprint& Blueprint, const FLayoutSpec& Layout)
	{
		if (Layout.Description.IsSet())
		{
			StoreField(Blueprint, DescriptionKey, Layout.Description.GetValue());
		}

		if (Layout.Tags.IsSet())
		{
			StoreTags(Blueprint, Layout.Tags.GetValue());
		}
	}

	bool ExportComponentMetadata(UWidgetBlueprint& Blueprint, FJsonObject& Asset, FString& Error)
	{
		FComponentMetadata Info;

		if (!ReadComponentMetadata(Blueprint, Info))
		{
			Error = Ui(TEXT("Invalid AutoBlueprint.Tags metadata."), TEXT("蓝图的 AutoBlueprint.Tags 元数据无效。"));
			return false;
		}

		Asset.RemoveField(TEXT("description"));
		Asset.RemoveField(TEXT("tags"));

		if (!Info.Description.IsEmpty())
		{
			Asset.SetStringField(TEXT("description"), Info.Description);
		}

		if (!Info.Tags.IsEmpty())
		{
			Asset.SetArrayField(TEXT("tags"), JsonTags(Info.Tags));
		}

		return true;
	}
}
