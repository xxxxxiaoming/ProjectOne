# P9 复用已有 Widget Blueprint

P9 在布局 Schema v1 中增加 `UserWidget` 引用节点和原生 `NamedSlot`。UE 5.3.2 本地验收已通过，记录见第 5 节（提交 `2525b6b`）。

## 1 编译与生成

在 UE 5.3.2 下完整编译 `ProjectOneEditor / Development Editor / Win64`。在普通编辑状态运行：

```text
Automation RunTests AutoBlueprint.P9
AutoBlueprint.GenerateFromFile Plugins/AutoBlueprint/Examples/p9_confirm.layout.json
```

第二条命令在 `/Game/UI/AutoBlueprintTests/P9` 生成组件 `WBP_Confirm`，其中的按钮 `BTN_Confirm` 暴露名为 `Caption` 的插槽，默认文字为 Confirm。要验收已有 UnLua 行为，在这个组件的 Class Settings 添加项目的 UnLuaInterface，将 GetModuleName 返回值设为 `AutoBlueprintTests.P9.Confirm`，编译并保存。已有脚本位于 `Content/Script/AutoBlueprintTests/P9/Confirm.lua`。纯布局验收可以直接使用已生成的组件。

然后执行：

```text
AutoBlueprint.GenerateFromFile Plugins/AutoBlueprint/Examples/p9_cashier.layout.json
AutoBlueprint.GenerateFromFile Plugins/AutoBlueprint/Examples/p9_settlement.layout.json
```

两个页面分别保存为 `WBP_Cashier` 和 `WBP_Settlement`。每条命令只生成一个蓝图。重复执行同一条命令会遇到 CreateOnly 同名保护。如果要在新目录复测，同时改三个目标包路径及两个页面的组件类路径。

## 2 布局怎么写

结算页的引用节点如下。外层 VerticalBox 决定 ConfirmAction 的 Slot；组件公开的 Caption 决定替换文字放在哪里。

```json
{
  "type": "UserWidget",
  "name": "ConfirmAction",
  "is_variable": true,
  "slot": { "type": "VerticalBox" },
  "class_path": "/Game/UI/AutoBlueprintTests/P9/WBP_Confirm.WBP_Confirm_C",
  "children": [
    {
      "type": "TextBlock",
      "name": "SettlementCaption",
      "is_variable": false,
      "slot": { "type": "UserWidget", "name": "Caption" },
      "properties": { "text": "Confirm settlement" }
    }
  ]
}
```

| 能力 | 写法与行为 |
| --- | --- |
| 复用已有组件 | `class_path` 填项目 `/Game` 下已编译保存的 Widget Blueprint 生成类完整路径，末尾包含 `_C`。父页面保存对该类的硬引用，每个引用节点有自己的实例名、变量开关和布局。 |
| 使用默认内容 | 省略引用节点的 children，或省略某个插槽的内容。Cashier 直接沿用组件内的 Confirm。 |
| 替换实例插槽 | 子项的 `slot.type` 填 `UserWidget`，`slot.name` 填暴露给实例的名称。一个名称最多填一次，名称按 UE FName 比较。要填多个控件时，把它们放在一个面板里再填入。 |
| 在组件里声明插槽 | 使用 `type: "NamedSlot"`，其节点名即暴露名。允许零个或一个默认子项，默认子项使用 `slot: {"type":"NamedSlot"}`。生成的插槽向实例开放。普通 Slot 边距和对齐由包裹内容的容器表达。 |
| 旧布局与业务逻辑 | 原有布局继续使用 v1；组件的脚本、事件和内部控件由原蓝图维护。运行时使用项目游戏 UnLua 环境，编辑器 Lua 继续负责生成。 |

## 3 本地检查步骤

1. 关闭并重开编辑器，在两个页面的 Designer 里选择 ConfirmAction，确认二者引用 WBP_Confirm。收银页显示 Confirm，结算页显示 Confirm settlement。打开源组件，确认其默认文字仍为 Confirm。
2. 在两个页面分别添加 UnLuaInterface，让 GetModuleName 均返回 `AutoBlueprintTests.P9.Page`，编译保存。验收脚本 Page.lua 在页面构建时向本页按钮实例提供回调，在本页 StatusText 显示点击次数。
3. 在测试关卡使用 Create Widget 创建两个页面实例，同时在左右两个可点击的区域中显示，例如把它们放进水平容器的两个子项。PIE 中分别点击收银页两次、结算页一次，预期各自显示 Clicks: 2 和 Clicks: 1。两个按钮均通过组件自己的 BTN_Confirm.OnClicked 进入同一份 Confirm.lua。
4. 在 Reference Viewer 检查两个页面均依赖 WBP_Confirm。将实际引用这两个页面的测试关卡加入 Win64 cook/打包入口，打包并打开该关卡，复查文字、按钮点击及独立计数。项目现有打包配置已包含 Content/Script。

## 4 自动化与失败诊断

| 检查 | 实际操作 |
| --- | --- |
| AutoBlueprint.P9.ReuseAfterReload | 在唯一目录生成组件及两个消费者，卸载三个包，仅显式重载两个消费者。检查组件依赖随之加载，创建两页实例，读取真实 NamedSlot 中的文字，核对引用类、父 Slot 和两个独立实例。 |
| AutoBlueprint.P9.ReferencesRejectBeforeWrites | 使用已保存的组件和曲线资产，检查错误类路径、非项目路径、自引用、缺失包、非 Widget 资产、组件有未保存修改、未知插槽和重复填槽。逐例检查错误位置及目标包在内存与磁盘均不存在。 |
| Scripts/Tests/p9_callbacks_test.lua | 离线执行上述两个游戏 Lua 模块，用模拟按钮检查回调归属、解绑和再次挂载。真实引擎点击与打包由第 3 节检查。 |

| 错误码 | 含义 |
| --- | --- |
| INVALID_WIDGET_CLASS_PATH | 类路径格式错误，或不在项目 /Game 下。 |
| WIDGET_CLASS_NOT_SAVED | 引用包尚未保存到磁盘，或该路径没有对应包。 |
| INVALID_WIDGET_CLASS | 该资产未提供指定的 Widget Blueprint 生成类。检查资产类型及类名。 |
| WIDGET_CLASS_NOT_READY | 组件有未保存修改、编译状态不合要求，或类不可实例化。 |
| CIRCULAR_WIDGET_REFERENCE | 引用了当前目标，或 UE 在源组件内检测到循环组合。 |
| UNKNOWN_NAMED_SLOT | 指定名称未向这个组件的实例开放。 |
| DUPLICATE_NAMED_SLOT | 同一实例的同一插槽收到了多个内容节点。 |

## 5 检查记录与本地验收

| 检查                                               | 状态   |
| ------------------------------------------------ | ---- |
| Schema v1、P2/P5/P8 离线回归及 P9 示例和 Lua 回调检查         | 云端通过 |
| Win64 UE 5.3.2 完整编译/UHT、P9 两项自动化与 P0–P6/P8 自动化回归 | ✅    |
| Editor Lua 生成三项资产、重开后默认文字和替换文字正确                 | ✅    |
| PIE 中共用原按钮脚本，两页实例点击分别更新本页                        | ✅    |
| Reference Viewer 依赖、测试关卡 cook/打包及打包版本点击          | ✅    |
