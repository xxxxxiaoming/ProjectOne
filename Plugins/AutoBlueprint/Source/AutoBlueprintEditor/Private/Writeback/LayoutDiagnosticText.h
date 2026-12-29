#pragma once

#include "AutoBlueprintText.h"
#include "AutoBlueprintTypes.h"

namespace AutoBlueprint
{
	// Keep diagnostic codes and property paths searchable in either editor language.
	inline FString LayoutDiagnosticText(const FAutoBlueprintDiagnostic& Diagnostic)
	{
		if (Diagnostic.Code == TEXT("UNSUPPORTED_COLOR_TABLE"))
		{
			return Diagnostic.Code + TEXT(" ") + Diagnostic.WidgetName + TEXT(" ") + Diagnostic.JsonPath + TEXT(" ") + Diagnostic.Message;
		}

		static const TMap<FString, FString> Chinese = {
			{TEXT("ASSET_ALREADY_EXISTS"), TEXT("目标资产已存在，请使用新包名。")},
			{TEXT("BUILD_WIDGET_NOT_IMPLEMENTED"), TEXT("尚不支持生成此控件。")},
			{TEXT("CIRCULAR_WIDGET_REFERENCE"), TEXT("控件存在循环引用。")},
			{TEXT("DUPLICATE_JSON_FIELD"), TEXT("JSON 包含重复字段。")},
			{TEXT("DUPLICATE_NAMED_SLOT"), TEXT("命名插槽重复。")},
			{TEXT("DUPLICATE_PACKAGE_TARGET"), TEXT("目标包重复。")},
			{TEXT("DUPLICATE_WIDGET_NAME"), TEXT("控件名称重复。")},
			{TEXT("ENTRY_INTERFACE_REQUIRED"), TEXT("列表项未实现所需接口。")},
			{TEXT("ENTRY_TEMPLATE_PROPERTY_UNAVAILABLE"), TEXT("无法读取列表项模板属性。")},
			{TEXT("INVALID_CHILD_COUNT"), TEXT("子控件数量不符合要求。")},
			{TEXT("INVALID_FIELD_TYPE"), TEXT("字段类型错误。")},
			{TEXT("INVALID_IMAGE"), TEXT("图片无效。")},
			{TEXT("INVALID_INSTANCE_VALUE"), TEXT("实例属性的类型、范围、枚举名或资源引用不合法。")},
			{TEXT("UNKNOWN_INSTANCE_PROPERTY"), TEXT("找不到该实例属性，请核对属性名。")},
			{TEXT("UNASSIGNABLE_INSTANCE_PROPERTY"), TEXT("该实例属性不可编辑或尚不支持赋值。")},
			{TEXT("INVALID_JSON"), TEXT("JSON 格式错误。")},
			{TEXT("INVALID_LAYOUT_PATH"), TEXT("布局路径无效。")},
			{TEXT("INVALID_OBJECT_PATH"), TEXT("资产对象路径无效。")},
			{TEXT("INVALID_PACKAGE_PATH"), TEXT("包路径无效，请检查目录和命名。")},
			{TEXT("INVALID_RESOURCE_TYPE"), TEXT("资源类型不匹配。")},
			{TEXT("INVALID_SCHEMA"), TEXT("布局协议无效。")},
			{TEXT("INVALID_SLOT"), TEXT("插槽与父控件不匹配。")},
			{TEXT("INVALID_SOURCE_PATH"), TEXT("源文件路径无效。")},
			{TEXT("INVALID_VALUE"), TEXT("属性值超出范围或格式不符合布局协议。")},
			{TEXT("INVALID_WIDGET_CLASS"), TEXT("控件类无效。")},
			{TEXT("INVALID_WIDGET_CLASS_PATH"), TEXT("控件类路径无效。")},
			{TEXT("LAYOUT_LIMIT"), TEXT("布局超过限制。")},
			{TEXT("MISSING_FIELD"), TEXT("缺少必填字段。")},
			{TEXT("MISSING_RESOURCE"), TEXT("资源不存在或未声明。")},
			{TEXT("RESOURCE_RESOLVE_FAILED"), TEXT("无法解析引用的资源。")},
			{TEXT("SCHEMA_UNAVAILABLE"), TEXT("无法读取布局协议。")},
			{TEXT("UNKNOWN_FIELD"), TEXT("布局中存在未知字段。")},
			{TEXT("UNKNOWN_NAMED_SLOT"), TEXT("找不到指定的命名插槽。")},
			{TEXT("UNSUPPORTED_FOCUS_BRUSH"), TEXT("不支持当前焦点画刷。")},
			{TEXT("UNSUPPORTED_SCHEMA_VERSION"), TEXT("不支持当前布局版本。")},
			{TEXT("UNSUPPORTED_SLOT_PROPERTY"), TEXT("不支持当前插槽属性。")},
			{TEXT("UNSUPPORTED_WIDGET"), TEXT("不支持当前控件。")},
			{TEXT("WIDGET_CLASS_NOT_READY"), TEXT("控件类尚未编译就绪。")},
			{TEXT("WIDGET_CLASS_NOT_SAVED"), TEXT("请先保存引用的控件类。")},
			{TEXT("WIDGET_TREE_BUILD_FAILED"), TEXT("无法重建控件树。")}
		};

		const FString* Translation = Chinese.Find(Diagnostic.Code);
		const FString Location = Diagnostic.Code + TEXT(" ") + Diagnostic.WidgetName + TEXT(" ") + Diagnostic.JsonPath;

		return Location + TEXT(" ") + Diagnostic.AssetPath + TEXT(" ")
			+ Ui(*Diagnostic.Message, Translation ? **Translation : TEXT("布局校验失败，请检查上述位置。"));
	}
}
