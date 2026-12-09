# P10 动态列表与条目容器

P10 在 Schema v1 中加入 ListView、TileView、TreeView 和 DynamicEntryBox。UE 5.3.2 本地验收已通过，记录见第 5 节（提交 `d234472`）。

## 1 编译、生成和绑定样例

1. 关闭编辑器，完整编译 UE 5.3.2 的 `ProjectOneEditor / Development Editor / Win64`。本次有一个供运行时样例使用的项目 UObject 数据类型 `P10ExampleItem`，需要经过 UHT。
2. 打开编辑器，运行下面两条控制台命令。自动化会在唯一目录生成自己的条目及页面，可以重复执行。

   ```text
   Automation RunTests AutoBlueprint.P10
   AutoBlueprint.GenerateFromFile Plugins/AutoBlueprint/Examples/p10_entry.layout.json
   ```

3. 在 `/Game/UI/AutoBlueprintTests/P10` 打开生成的 `WBP_Row`。在 Class Settings 添加 **User Object List Entry** 和 **UnLuaInterface**。让 GetModuleName 返回 `AutoBlueprintTests.P10.Entry`，编译并保存。已有业务条目只需实现对应接口，使用自己的脚本即可。
4. 运行 `AutoBlueprint.GenerateFromFile Plugins/AutoBlueprint/Examples/p10_views.layout.json`。打开生成的 `WBP_Views`，添加 UnLuaInterface，让 GetModuleName 返回 `AutoBlueprintTests.P10.Views`，编译并保存。每条生成命令各写一个蓝图，重复生成同名目标受 CreateOnly 保护。
5. 在测试关卡的 BeginPlay 用 Create Widget 创建 WBP_Views 并 Add to Viewport。开启鼠标光标和 UI 输入；为完整显示样例，使用至少 900 × 540 个布局单位的视口。

## 2 布局协议

```json
{
  "type": "TileView",
  "name": "Tiles",
  "is_variable": true,
  "entry_class_path": "/Game/UI/AutoBlueprintTests/P10/WBP_Row.WBP_Row_C",
  "slot": { "type": "Canvas", "offsets": [273, 40, 350, 240] },
  "properties": {
    "entry_width": 105,
    "entry_height": 44,
    "entry_spacing": [3, 3],
    "orientation": "Vertical",
    "selection_mode": "Single"
  }
}
```

四种容器均要求 `entry_class_path` 指向已编译并保存的项目 Widget Blueprint 生成类。可以省略 children，显式填写时只能是空数组。父容器仍决定这个控件自身的 slot。数据对象和树节点的父子关系由运行时提供。

| 控件 | 可设字段与默认值 | 条目如何产生 |
| --- | --- | --- |
| ListView | selection_mode 默认 Single，可选 None、SingleToggle、Multi；orientation 默认 Vertical，可选 Horizontal；entry_spacing 默认 [0,0] | 接收 UObject 数据项，UMG 为可见范围分配和复用条目 |
| TileView | 同 ListView；entry_width、entry_height 默认 128，范围 1–16384。Vertical 按行排，Horizontal 按列排 | 所有格使用同一尺寸；绑定的数据随滚动变化 |
| TreeView | selection_mode、entry_spacing 同 ListView，纵向显示 | 添加根数据项，通过 On Get Item Children 提供后代，并按数据项设置展开状态 |
| DynamicEntryBox | entry_spacing 默认 [0,0]，使用原生默认排列方式 | 按需 Create Entry，Reset 后可再次创建。条目可用普通 Widget Blueprint |

ListView 和 TreeView 另支持可选 background_color，填写 0–1 的线性 RGBA，省略时沿用原生背景。TileView 的 UE 5.3 原生布局使用自己的平铺样式。

entry_spacing 为水平、垂直间距，使用 Slate 布局单位，取值 0–16384。ListView 在滚动轴上留间距，TileView 使用两个方向。前三种控件的条目缺少 User Object List Entry 接口时，预检返回 `ENTRY_INTERFACE_REQUIRED` 并指向 `.entry_class_path`。缺失包、自引用及未就绪类沿用 P9 的诊断；非空 children 返回 `INVALID_CHILD_COUNT`。原有 Schema v1 布局继续使用原字段。

## 3 Designer、PIE 和打包验收

在 Designer 检查控件位置、条目类、选择模式和格子大小。Designer 的预览行由 UMG 提供。重新打开页面后，进入 PIE，按下表检查有真实数据时的表现。

| 操作 | 应看到的结果 |
| --- | --- |
| 首次打开，然后点 Check rows | 列表显示深蓝背景，网格按列横向排列。列表和网格共享 200 项，从 Row 001 开始；两者的 visible 大于 0 且小于 200。树初始只有 Group，动态区域有三个 Badge |
| 按 Ctrl 点击列表中的两个不同数据项，再在网格中单击两项 | 列表支持多选，网格每次保留一项选择 |
| 多次点 Scroll，在首尾间切换，滚动稳定后点 Check rows | 首尾分别能看到 Row 001 和 Row 200。Rows 和 Tiles 的 reused 应出现正数，表示同一可见条目实例先后绑定过不同的 UObject。检查按钮会逐项比较屏幕文字和 UE 分配的当前对象 |
| 点 Edit items，再来回滚动并检查 | 第一个对象改为 Updated 1，原第二项移除，新对象 Inserted 1 插在第二位。列表和网格都回到顶部并更新。再次编辑数字递增，滚动后不出现旧文字或 stale 提示 |
| 点 Expand / fold 两次 | 树先显示 Group 下的 Child A 和 Child B，再折叠为仅显示 Group；每一步稳定后点 Check rows 检查当前数据 |
| 点 Clear / create 两次 | 三个 Badge 全部移除，然后重新创建三个。DynamicEntryBox 的每个条目均由页面显式创建并设置文字 |
| 保存后重启；在打包版本打开测试关卡 | Reference Viewer 中 WBP_Views 硬引用 WBP_Row。把实际引用 WBP_Views 的关卡加入 cook，验证两个蓝图、运行时脚本及树数据在打包游戏中生效 |

## 4 测试具体做什么

| 名称 | 检查内容 |
| --- | --- |
| AutoBlueprint.P10.SavedViewsAndEntries | 自动创建实现 UserObjectListEntry 的条目蓝图，生成页面，卸载两个包，仅加载页面。核对条目类随之加载，以及四种控件的实际类、选择、间距和格子尺寸。创建页面实例，添加/移除 UObject 并检查 DynamicEntryBox 创建、清空和再创建 |
| AutoBlueprint.P10.EntryPreflight | 用真实普通条目验证三种视图的接口拒绝，以及缺包、自引用、静态子节点、零宽度的诊断及位置；逐例检查内存和磁盘没有目标包。最后验证同一个普通条目可以供 DynamicEntryBox 使用 |
| p10_schema_test.py | 验证示例页面和 20 个非法字段、范围与静态子节点用例 |
| p10_runtime_test.lua | 用模拟视图运行样例 Lua，检查插入、更新、移除、条目释放后重绑，以及故意错绑时检查按钮能识别旧文字。真实的 UMG 回收和 Slate 排版由第 3 节验证 |

运行时样例由项目中的 P10ExampleItem、Entry.lua 和 Views.lua 组成。P10ExampleItem 保存显示文字和子项，并为 TreeView 提供子项查询回调。已有业务可以直接提供自己的 UObject 类型。插件的生成流程不依赖该样例类型。

## 5 检查记录与本地验收

| 检查                                                | 状态   |
| ------------------------------------------------- | ---- |
| P10 Schema、样例 Lua 数据更新与重绑、旧协议与 Lua 离线回归           | 云端通过 |
| UE 5.3.2 Win64 完整编译/UHT，P10 两项 UE 自动化和已有 UE 自动化回归 | ✅    |
| Lua 生成、Designer 预览和保存重开                           | ✅    |
| PIE 中列表虚拟化、复用、选择及数据增删改，TileView 排布与刷新             | ✅    |
| TreeView 子项和展开/折叠，DynamicEntryBox 清空与再创建          | ✅    |
| 条目资产依赖、测试关卡 cook/打包及打包版交互                         | ✅    |
