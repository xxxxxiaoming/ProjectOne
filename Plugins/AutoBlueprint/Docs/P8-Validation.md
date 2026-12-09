# P8 基础布局与滚动验证

本阶段扩展 Schema v1，沿用现有 Lua 命令与 C++ 生成入口。UE 5.3.2 本地验收已通过，结果见第 5 节（提交 `e9f21e8`）。

## 1 编译与生成

在 Win64 完整编译 `ProjectOneEditor / Development Editor`，启动编辑器，在普通编辑状态下依次执行：

```text
Automation RunTests AutoBlueprint.P8
AutoBlueprint.GenerateFromFile Plugins/AutoBlueprint/Examples/p8_panels.layout.json
```

生成目标为 `/Game/UI/AutoBlueprintTests/WBP_P8_Panels`。示例设计尺寸为 680 × 540，所有内容均使用原生控件。重复生成同名目标会触发 CreateOnly。自动化另用唯一包名，允许连续运行。

## 2 控件和 Slot 字段

根节点省略 Slot，每个非根节点使用其父容器对应的 Slot 类型。边距按左、上、右、下填写，默认全零。下表的“对齐”指 `horizontal_alignment` 和 `vertical_alignment`，默认均为 `Fill`。尺寸使用 Slate 布局单位。

| 父控件 | 控件 properties | 直接子项的 slot |
| --- | --- | --- |
| ScrollBox | `orientation` 默认 Vertical，可选 Horizontal。内置滚动条 `scrollbar_visibility` 取 Visible（默认）、Hidden 或 Collapsed。Visible 允许原生滚动条按内容显示 | ScrollBox，支持 padding 和对齐，按 JSON 顺序排列 |
| WrapBox | `orientation` 默认 Horizontal，可选 Vertical。`wrap_size` 省略时按容器可用空间换行，显式值为主轴换行尺寸（0.001–16384）。`inner_slot_padding` 为相邻子项的水平和垂直间距，默认 [0,0] | WrapBox，支持 padding 和对齐 |
| GridPanel | 单元格位置和跨度由各子项指定 | Grid，支持 row、column（从 0 开始，默认 0），row_span、column_span（默认 1），padding 和对齐 |
| UniformGridPanel | `min_slot_width`、`min_slot_height` 默认 0。`slot_padding` 为所有单元格的统一边距 | UniformGrid，支持 row、column 和对齐。单项 padding 会在预检时报错 |
| StackBox | `orientation` 默认 Vertical，可选 Horizontal | StackBox，支持 padding、对齐、size_rule（默认 Auto，可选 Fill）和 fill（默认 1，表示 Fill 权重） |
| WidgetSwitcher | 可选 `active_index` 从 0 开始，在所有页面挂载后应用。省略时有子项就显示首页，也允许空容器。显式索引必须指向已有页面 | WidgetSwitcher，支持 padding 和对齐，子项顺序决定页索引 |
| SafeZone | `pad_left`、`pad_right`、`pad_top`、`pad_bottom` 分别控制各边，默认全开 | SafeZone，最多一个子项，支持 padding 和对齐 |

网格坐标取整数 0–1023，跨度取整数 1–1024。旧布局继续使用 v1，无需迁移。P9 的蓝图引用和 P10 的数据驱动控件在后续阶段开发。

## 3 在编辑器和运行时看什么

1. 关闭并重新打开编辑器，在 Designer 打开示例蓝图。检查顶部两组内容按垂直、水平排列，中间的 Tag 能换行，Grid 标题跨两列，UniformGrid 的两个单元格等大。
2. 在测试关卡通过 Create Widget 和 Add to Viewport 显示已保存的蓝图。顶部左框隐藏滚动条，使用滚轮滚到 Line 6，在右框拖动水平滚动条到 Column 5。确认 StackBox 中 Auto 项按内容占宽，Fill 项取得剩余空间。
3. 检查初始页文本为 Second page。在运行时通过 Pages 的 Set Active Widget Index 切到 0，检查文本为 First page。
4. 在 Designer 选择带非零安全区的设备预览，检查右下 Safe area 文本的边距。示例四边按左关、右开、上开、下关配置。在 Details 切换右侧开关作对照，观察文本随右侧安全区移动。普通桌面视口的安全区可能是零。

## 4 自动化检查

| 检查 | 实际检查内容 |
| --- | --- |
| AutoBlueprint.P8.PanelsSaveReload | 读取同一示例，使用独立包名生成并保存，卸载包再从磁盘加载。分别在蓝图模板和 CreateWidget 创建的实例上核对七类容器、真实 Slot、关键属性、顺序和初始页 |
| AutoBlueprint.P8.InvalidPanelsNoWrites | 检查空容器显式选页、页索引越界、负行号、零列跨度、UniformGrid 单项 padding、父 Slot 错配和 SafeZone 两个子项。每例检查诊断码及 JSON 路径，确认内存和磁盘均无目标包 |
| Scripts/Tests/p8_contract_test.py | 离线核对示例覆盖七种父容器及对应子 Slot，逐项验证字段合法值和非法值。实际滚动、换行和设备安全区效果由第 3 节验证 |

## 5 检查记录与本地验收

| 检查                                      | 状态   |
| --------------------------------------- | ---- |
| P2、P5、P8 离线协议检查、P7 收银布局兼容检查、已有 Lua 离线回归 | 云端通过 |
| Win64 UE 5.3.2 完整编译/UHT                 | ✅    |
| P8 两项 UE 自动化、P0–P6 自动化回归                | ✅    |
| 通过 Lua 命令生成并重开示例蓝图                      | ✅    |
| 两轴滚动、换行、两种网格、StackBox、切页及设备安全区预览        | ✅    |
