# Widget Instance Properties 验收

配套[实现方案](WidgetInstanceProperties-Design.md)和[开发计划](WidgetInstanceProperties-Plan.md)。验收状态以第 5 节为准。第一阶段见第 1 至 4 节，第二阶段见第 1 节及第二阶段两项。第三阶段见第 1 节及第三阶段专项，Brush 增加 UI 域材质。

## 1. 离线回归

从项目根目录运行，使用 Lua 5.4 和带 jsonschema 的 Python 3。PowerShell 示例

```powershell
$tests = "Plugins/AutoBlueprint/Scripts/Tests"
Get-ChildItem "$tests/*_test.lua" | ForEach-Object {
    lua $_.FullName
    if ($LASTEXITCODE) { throw $_.Name }
}
Get-ChildItem "$tests/*_test.py" | ForEach-Object {
    python -X utf8 $_.FullName
    if ($LASTEXITCODE) { throw $_.Name }
}
```

其中 `asset_index_test.py` 使用临时索引和表明细，检查 v1/v2/v3 读取、旧查询条件、材质域、同文多个 Key、重复字段、身份错配和非法路径等。

## 2. UE 编译与自动化

编译 UE 5.3.2 Win64 Development Editor。使用正常渲染打开工程，在 Output Log 中逐组执行，等上一组完成后再运行下一组。

```text
Automation RunTests AutoBlueprint.InstanceResources
Automation RunTests AutoBlueprint.AssetIndex
Automation RunTests AutoBlueprint.P4
Automation RunTests AutoBlueprint.P6
```

- `InstanceResources.TableFiles` 在 Saved 的临时目录读 v1，预览后写 v2。验证旧记录保留、仅变更明细、大小写不同的 Key、过期确认、缺失修复及损坏文件保护。
- `InstanceResources.ResourceUses` 用内存资产检查材质实例的父级、UI 与 Surface 域、两个别名引用同一对象、报告类型及 Image 误用字符串表。不得创建目标蓝图。
- 比较运行前后的 `Config/DefaultGame.ini`、`UIBlueprintResources/`，自动化不应改动共享文件。

## 3. 保存、重建与查询

在独立测试工作区备份原索引、明细和设置，保留一份含贴图和蓝图的 v1 索引。手动测试使用收录范围内的普通目录，例如 `/Game/UI/IndexCheck/`，避开自动化排除目录。

1. 仅启动编辑器，确认未自动改写 v1。执行 `AutoBlueprint.RebuildAssetIndex`，检查升级提示后取消，文件保持不变。再次预览并确认，核对主文件版本为 3，旧记录、历史哈希和组件信息保留。另从 v1 备份验证未确认重建前首次正常增量写入为 v2。
2. 创建并保存 UI 和 Surface 两个材质，分别建立材质实例。核对索引中实例的 `parent` 是直接父级，`material_domain` 是继承后的域。排除目录的资产不应新增记录。
3. 在 A、B 子目录各建一张 ST_UI，各添加 Confirm、Accept 两个 Key，源文均为“确认”。保存后核对两条 `entries_file` 各指向自己的 JSON。重启后执行以下查询。

```powershell
$query = "Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py"
python -X utf8 $query --directory /Game/UI/IndexCheck/ --material-domain UI
python -X utf8 $query --directory /Game/UI/IndexCheck/ --type MaterialInstanceConstant --material-domain Surface
python -X utf8 $query --directory /Game/UI/IndexCheck/ --type StringTable --text 确认
python -X utf8 $query --directory /Game/UI/IndexCheck/ --key Confirm --text 确认
```

前两条分别返回 UI 域资产、Surface 域实例。后两条分别返回 4 条和 2 条候选，包含表路径、Key 和源文。修改 A 表 Confirm 为“确定”并保存，只有 A 表明细应变化。切换中英文后重建，核对源文不随显示语言变化。

## 4. 写入保护与清理

仅在测试副本操作。每项前后用 `Get-FileHash` 核对相关文件，测试后恢复权限和内容。

| 操作 | 预期 |
| --- | --- |
| 移走一份明细，执行文本查询，再重建 | 查询非零退出并报告路径。重建列出待补文件，取消不写，确认后恢复。无匹配的正常查询返回空列表 |
| 替换明细的 object_path 或破坏 JSON | 查询失败，不输出部分候选。重建拒绝覆写，恢复备份再试 |
| 打开预览后从外部修改索引、明细或目录设置 | 旧确认失效，重新预览或报告文件异常，不能直接覆盖 |
| 移走两份明细，在预览后锁定其中一个目标目录使其无法写入 | 若先写成功了一份，提示已发布文件和失败路径。主索引不得提前引用未写完的明细。解除限制后重新预览补齐 |
| 将待更新文件设为只读后保存资产 | 资产仍保存，日志记录写入失败。恢复可写后重建 |
| 移动表并重建，执行 AutoBlueprint.CleanAssetIndex | 新路径被登记。旧记录经勾选确认才移除，日志列出保留的旧明细，不自动删除文件 |

结束后仅移除本次测试创建的资产和明细，恢复测试前的索引和目录配置，核对 Git 差异。

### 第二阶段 · 编译和自动化

重新编译 ProjectOneEditor，包含项目模块新增的示例父类。运行第 1 节全部脚本，再在普通 D3D12 编辑器中逐组运行以下命令。

```text
Automation RunTests AutoBlueprint.InstanceProperties
Automation RunTests AutoBlueprint.InstanceResources
Automation RunTests AutoBlueprint.AssetIndex
Automation RunTests AutoBlueprint.P9
Automation RunTests AutoBlueprint.LayoutWriteback
Automation RunTests AutoBlueprint.P4
Automation RunTests AutoBlueprint.P6
```

- `Preflight` 创建测试组件，检查属性发现、枚举、int64 边界、重复字段、只读属性、聚合值临时重建。将合法 PNG 引用给材质属性，验证导入前拒绝，没有纹理包或父蓝图。
- `RoundTrip` 编译保存并卸载父蓝图，重载并实例化，检查模板、显示文字和默认值。导出仅保留两处金额覆盖。然后修改不支持的数组，验证独立导出和关联回写各报告一个跳过项，并用结果重新生成。两次操作预期各有一条 `INSTANCE_PROPERTY_SKIPPED` 警告。
- 自动化创建的蓝图位于 `/Game/UI/AutoBlueprintTests/P11_<GUID>/`，不进共享索引。比较前后共享设置与索引，结束后在 Content Browser 仅移除本轮目录。

### 第二阶段 · 三个按钮共用一个蓝图

1. 在测试工作区创建 Widget Blueprint，选父类 `InstanceAmountExample`，保存到 `/Game/UI/AutoBlueprintTests/Instances/WBP_DenomButton`。添加 Button，子控件为名叫 `AmountLabel` 的 TextBlock。示例父类在 NativePreConstruct 显示 Amount，初始值 1。编译保存，标记为可复用并再保存。确保目录在索引范围内。
2. 在项目根目录查询。Amount 应可赋值，声明类为 `/Script/ProjectOne.InstanceAmountExample`。ClickSounds、TargetWidget 为 false，内部成员和 ReadOnlyAmount 不应出现。AmountStyle 只列 Normal 和 Emphasis。旧索引缺少 assignable 时，重新保存组件或确认重建后再查。

```powershell
python -X utf8 Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --reusable --property Amount --assignable
```

3. 将 `Plugins/AutoBlueprint/Examples/instance_amounts.layout.json` 复制到项目 `UIBlueprintLayouts/`，确保目标 WBP_Amounts 尚不存在。在 Output Log 执行 Lua 入口。

```text
AutoBlueprint.GenerateFromFile UIBlueprintLayouts/instance_amounts.layout.json
```

4. 重启后在 Designer 和 PIE 中核对三个实例显示 1、5、10，检查按钮原资产仍为 1。检查现有 P9 两页、Named Slot、无实例配置和空对象仍正常。将第二个实例改为 8，保存选否，JSON 不变。再改为 9，保存选是，JSON 仅保留 9、10 两项。修改组件默认值为 2 后用新包路径重新生成，应显示 2、9、10。
5. 将组件默认 AmountIcon 设为已保存贴图。用新的目标名测试省略、null、资源别名三种输入，分别继承、清空、指定图片。检查回写保留 null。同图用于原生 Image 和组件时 resources 中仅一条。AmountMaterial 可复用 Surface 或 UI 材质及实例，错用纹理必须失败。再用 Blueprint Enum 核对索引内的 name 可用于赋值，显示名别称不能代替内部名。
6. 在关联页面同时修改 Amount 和 ClickSounds，确认回写后仅弹一次汇总，Amount 正常写入，ClickSounds 需重新生成后手动补回。在未关联副本通过「导出布局 JSON」复验。日志须列出蓝图、控件、字段、类型、原因和计数。改回默认数组应无警告。中英文各检查一次。
7. 同时加入不支持的 ProgressBar 或将 JSON 设为只读，确认整体失败，无部分成功提示。原 JSON 字节不变，独立导出失败不产生文件。复测首次绑定及跨包保护。恢复测试配置、只读状态和索引备份，仅清理此次新增的文件与资产。

| 诊断码 | 含义 |
| --- | --- |
| UNKNOWN_INSTANCE_PROPERTY | 属性不存在或大小写不匹配 |
| UNASSIGNABLE_INSTANCE_PROPERTY | 无实例编辑权限或类型尚不支持 |
| INVALID_INSTANCE_VALUE | 数值、枚举、资源引用或字段类型不合法 |
| INSTANCE_PROPERTY_SKIPPED | 文件已写入，所列不支持的实例差异需手动恢复 |

### 第三阶段 · Brush 与 FText

方案 A 补验时，在原生状态、组件 Tint 和描边分别输入 Panel 和未知表名，并保留待导入 PNG。确认报 UNSUPPORTED_COLOR_TABLE、无新包。给已关联和独立蓝图手动设置色表，检查保存成功、拒绝弹窗及日志、原文件逐字节不变或目标不存在。再用含旧引用的源文件删除对应控件后复测。普通按钮及只改 Normal 应可往返。

使用独立的 Win64 副本。记录提交 SHA，备份共享设置、索引、表明细、布局和已有 QA 资产。记录原 SHA-256。下面的新增检查还没有在云端执行 UE 编译或运行。

1. 关闭编辑器，编译 UE 5.3.2 的 ProjectOneEditor Win64 Development，包含新增的示例父类属性。运行第 1 节全部离线回归。以普通 D3D12 启动，逐组运行第二阶段编译和自动化命令，补跑以下各组。记录每组通过、失败、跳过和预期警告。

   ```text
   Automation RunTests AutoBlueprint.P2
   Automation RunTests AutoBlueprint.P5
   Automation RunTests AutoBlueprint.P8
   Automation RunTests AutoBlueprint.P10
   ```

2. 在 InstanceProperties 组核对 Preflight、RoundTrip、BrushFields、Appearance、NativeAppearance、BrushColorIdentity。BrushFields 对照反射字段集合，另查本机 SlateBrush.h、SlateColor.h 和 Designer，逐项核对[映射表](WidgetInstanceProperties-Design.md#51-第三阶段字段映射)。Appearance 验证组件编译保存、卸载重载、身份、差异和还原。NativeAppearance 检查 Button 四态和 TextBlock。InstanceResources 组检查材质域、表类型和 Key。原 RoundTrip 仍预期两次跳过 ClickSounds。
3. 按第二阶段三个按钮示例准备 WBP_DenomButton。在同目录保存 UI 域材质的实例 MI_Panel、字符串表 ST_UI（Confirm 和 Accept 两个 Key 均设源文“确认”）及 400 × 160 贴图。将组件 AmountBrush 默认尺寸设为 200 × 80，默认资源设为非空贴图，圆角设为 8，AmountTitle 设为普通文本。编译、保存可复用按钮并查询索引，两个字段均应为 assignable。为检查运行时显示，可在测试按钮内加 Image 和另一个 TextBlock，在 PreConstruct 将 AmountBrush 和 AmountTitle 分别赋给它们。原 AmountLabel 仍负责面额。
4. 复制 [instance_appearance.layout.json](../Examples/instance_appearance.layout.json) 到项目 UIBlueprintLayouts，确保目标不存在。执行以下命令。生成后重启并检查 Designer、PIE、模板和类默认值。

   ```text
   AutoBlueprint.GenerateFromFile UIBlueprintLayouts/instance_appearance.layout.json
   ```

5. Header 为 400 × 80，逐角半径 12、12、4、4，描边宽 2。组件换材质后仍为 200 × 80，描边宽 3，其余沿用组件默认。换用 400 × 160 贴图、清空资源、显式覆盖尺寸分别用新包测试。前两种保持 200 × 80，显式尺寸优先，清空回写保留 null。用 Image、Border、Button 四态逐项切换绘制模式、镜像、平铺、Tint 和描边规则。检查 ListView、TreeView 新背景与旧 background_color 单独往返，两者同时输入拒绝。
6. 确认关联回写和未关联独立导出均能用新包重新生成。检查同一 MI_Panel 和 ST_UI 在各自文档中只声明一次。只改组件描边宽度时，其他继承的子字段不应固化。将实例题字从 Confirm 改为 Accept，同文也应写出新 Key。检查空字符串、U_ 原文和显式 Shop / ConfirmPurchase / 确认购买。切换中英文，核对源文、表路径和 Key 不变，无旧包命名空间或翻译混入，表资产字节不变。拒绝回写、只读文件、不支持的控件及未保存资源继续按第二阶段三个按钮示例检查失败保护。
7. 保留一个合法的待导入 PNG，分别叠加错误的 Surface 材质、错误表类型、未注册表、缺失 Key、混合文本对象、非法颜色或描边字段。逐项检查失败路径及诊断，缺 Key 应为 MISSING_STRING_TABLE_KEY。确认没有创建贴图或蓝图。运行 [P4](P4-Validation.md)、[P7](P7-Validation.md)、[P9](P9-Validation.md) 视觉样例，固定并记录视口、字体、DPI 和 RHI。关闭编辑器后另以 -NullRHI 复跑 P4，核对序列化尺寸，视觉只在正常渲染下验收。若 ImageSize.X 再失败，先保存纹理路径、平台数据、导入尺寸、实际值、预期值和加载时序，再重启复跑，保留首轮记录。
8. 通过 Content Browser 只移除本轮新建的 `P11_<GUID>` 目录和手工测试资产，删除本轮布局副本，恢复隔离副本的配置和索引备份，核对原文件哈希和 Git 差异。把实际结果记在第 5 节第三阶段表中。

### 4.1 类型描述及索引

**4.1 待 UE 验收。** 本轮只执行本节和相关历史回归。4.2 至 4.5 分别等授权后再验。

- 在隔离副本编译 ProjectOneEditor，运行第 2 节的自动化及 AutoBlueprint.AssetIndex.SharedTypes。SharedTypes 读取与 Python 相同的 v3 样例，在 Saved 临时目录验证 v2 增量保存、确认升级、冲突保护、间接引用清理和缺失引用。InstanceProperties 核对 ClickSounds 有 element 且 assignable=false。
- 从仓库根目录运行以下命令，预期展开后可见 Cost.members.Price，默认价 10。追加 --raw 应只见 type_ref，追加 --assignable 应返回空列表，文件字节不变。

```powershell
python -X utf8 Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --index Plugins/AutoBlueprint/Scripts/Tests/Fixtures/AssetIndex-v3.json --property ProductInfo
```

- 手建两个可复用蓝图，各公开同一蓝图结构体属性，内含带下划线的数值成员，默认值分别设为 10、20。保存并确认重建，核对公共定义只有一份、成员名无内部 GUID、默认值独立。单独保存结构体应提示重建。再检查原生结构体、容器与 TSubclassOf 的描述，均不得开放顶层赋值。按 [AssetIndex 第 4.3 节](AssetIndex-Validation.md) 回归保存后立即退出。记录升级前后文件、取消结果、错误日志与进程退出码，恢复配置及索引，仅清理测试数据。

使用隔离工程和 [v3 示例](AssetIndex-v3.md)。记录分支、提交、UE 版本及初始配置、索引、预览、布局和目标包。每项记录输入、实际输出、退出码与证据路径。

1. **离线与迁移。** C++ 和 Python 各验 v1、v2，使用同一份 v3 文件。验证旧版只读不变、取消升级字节不变、确认重建后只存一份 ProductInfo 和 Money。比较默认展开和 --raw，两组件价格分别为 10 和 20。删除 Money、制造循环、未知字段、重复键、超深或超大输入，检查拒绝、定位和原文件保护。
2. **增量与清理。** 只改卡片库存，购物车默认值不变。修改共享成员后核对两个组件，无法同步时应提示重建。模拟并发改动，不覆盖他人记录。依次移除所有引用，仍有任一直接或间接引用时不能清掉类型。核对清理预览、取消及确认结果。
3. **反射和查询。** 普通渲染模式逐组运行 Automation RunTests AutoBlueprint.AssetIndex、Automation RunTests AutoBlueprint.InstanceProperties、Automation RunTests AutoBlueprint.LayoutWriteback。核对 Reflection、ReviewCases 和 SharedTypes 均执行。检查只读、含不支持成员及依赖布局别名的结构体省略 defaults，空数组为 []，非空且元素无法表示时省略 defaults。用临时索引把 Price 改为字符串，普通查询、--raw 和 --name NoMatch 均须非零退出并报出 Cost.Price，文件不变。
4. **未保存定义。** 建立 WBP_Card → ST_ProductInfo → ST_Money，再让另一个组件直接引用 ST_Money。全部保存并重建，备份索引。改名 ST_Money 的成员但不保存，分别重建和只保存组件。检查原定义及记录未被新名称覆盖，日志包含结构体路径和保存后重建提示。再执行 Save All，等一个正常 Tick，确认未写入混合定义，按提示重建后两个组件均为新名称。
5. **恢复资产。** 用独占一种结构体的临时组件完成重建，关编辑器后将该测试包移到 Content 之外。重开并等扫描完成，清理时选中缺失记录。在第二次询问是否清理公共类型时把临时包放回原处，再确认。检查重新扫描后不再移除该记录及其类型，资产字节不变。再分别修改配置和临时索引，核对不会按旧预览覆盖。
6. **退出和回归。** 用上述组件修改价格、编译、保存后立即退出，按 [AssetIndex 第 4.3 节](AssetIndex-Validation.md) 核对确有待写记录、退出码、重开后的价格和公共类型。未测到待写记录时重试。检查 TargetWidget 可见但不可赋值，内部控件及 BindWidget 不收录。布局输入复杂属性须预检失败，手改后回写和独立导出须提示 INSTANCE_PROPERTY_SKIPPED，显式 color_table 仍拒绝整份输出。还原临时配置、索引及测试包。

7. **Brush 默认值和批量写入。** 在隔离副本运行 `Automation RunTests AutoBlueprint.AssetIndex.BrushDefaults`。检查合法数组保留元素，实际为空的数组写 []。分别输入左边距 2、宽度为负的图片、负描边宽度、负圆角半径。检查数组混合合法和非法元素、结构体成员、Map 值及结构体数组均省略整个顶层 defaults，原值不变。日志应显示 WBP_Card 路径、ButtonStyles[1].margin 等位置、值和原因，每次采集同一属性只报首个越界项。检查临时文件合并写入后能重新读取，ButtonStyles 保留 element 及赋值标记，StylesById 的合法值仍在，另一组件的 Stock 已更新为 37。
8. **损坏文件和历史回归。** 运行 `Automation RunTests AutoBlueprint.AssetIndex.ReviewCases` 和第 1 节的 asset_index_test.py。非法 Brush 写入临时索引后，C++ 读取和合并应失败，三种 Python 查询均应拒绝，诊断含组件及 Probe.defaults[0]，文件字节不变。以 D3D12 运行 `Automation RunTests AutoBlueprint.P4.SaveReloadAndLua`，确认引用已保存贴图的 Brush 数组保留描述、静默省略默认值。复查色表拒绝、第三阶段合法 Brush 生成及两种导出和第 6 项退出流程。

### 4.2 结构体

在 C++ 和蓝图结构体分别将 Cost.Price 改为 8.5，保存、卸载、重载并实例化。核对 Currency、Stock 和组件类默认值未改。还原价格后回写应省略该差异。重命名、重编译及含下划线成员须重新解析，旧名和歧义不得误赋值。
### 4.3 容器

测试含结构体、资源和枚举的合法组合，比较省略、空数组、重排及重复导出。重复 Map 键、重复 Set 元素、错误元素和非法资源须定位到具体路径。省略继承，[] 清空，null 拒绝。

### 4.4 类引用

测试原生类和蓝图别名，缺失类、错误父类、禁止的抽象类和循环依赖均不得导入资源或创建目标包。
### 4.5 综合回归

Designer 手改后分别回写、独立导出，换未占用包名再生成并逐字段比较。混合可写和不可表达成员，核对 INSTANCE_PROPERTY_SKIPPED、整个容器跳过及手动恢复提示。显式色表仍整份拒绝。回归前三阶段、AssetIndex、LayoutWriteback 及 [保存后立即退出](AssetIndex-Validation.md)第 4.3 节。恢复配置，只清理本次创建的文件。

## 5. 检查记录与本地验收

### 第一阶段 · 资源索引与管理

| 检查项 | 状态 | 结果 |
| --- | --- | --- |
| 离线回归 | ✅ | • 本地 8 个 Lua 5.4.4 和 5 个 Python 脚本均成功退出。<br>• 资源索引 12 项中 11 项通过，符号链接用例因 Windows 权限跳过。<br>• 同一越界路径检查用目录联接补验通过。 |
| UE 编译与自动化 | ✅ | • UE 5.3.2 Win64 Development Editor 编译通过。<br>• D3D12 下 InstanceResources 2 项、AssetIndex 3 项、P4 5 项、P6 5 项通过。<br>• P4 首轮有 1 项报 `Brush.ImageSize.X` 无法复现，重启后单项及整组复跑均通过。<br>• 自动化前后共享配置、索引和明细文件一致。 |
| 索引升级、增量保存与重建 | ✅ | • 编辑器启动和取消预览均保留 v1。<br>• 确认重建和首次正常保存各自将 v1 升级至 v2，保留 2 条贴图记录的 MD5 和 1 条蓝图记录。<br>• 核对 UI、Surface 材质、实例直接父级和继承域、排除目录，以及两张同名表各自的明细路径。 |
| 离线查询与源文更新 | ✅ | • 重启后查询得到 3 个 UI 域资产、1 个 Surface 实例、4 条同文候选及 2 条 Confirm 候选，无匹配返回空数组。<br>• 修改 A 表 Confirm 仅更新 A 表明细。<br>• 切换中英文并重建，源文和索引均保持原样。 |
| 写入保护、恢复与清理 | ✅ | • 缺失明细可取消或重建恢复。<br>• 身份错配和损坏 JSON 均拒绝覆写。<br>• 外部修改索引、明细或目录设置后，旧确认失效并刷新预览。<br>• 部分写入失败时提示已写和失败路径，主索引保持原样，解除限制后重建补齐。<br>• 明细只读时资产仍保存，日志记录失败路径。<br>• 移动后新路径已登记，取消清理保留旧记录，勾选确认后只移除旧记录。<br>• 资产和明细文件保留，日志列出保留的旧明细。 |

### 第二阶段 · 实例属性核心

| 检查项 | 状态 | 结果 |
| --- | --- | --- |
| 离线回归 | ✅ | • 本地执行 8 个 Lua 5.4.4 和 6 个 Python 脚本，均成功退出。<br>• 资源索引 13 项中 12 项通过，Windows 跳过符号链接用例，改用目录联接补验越界拒绝。<br>• 实例属性 Schema 和三按钮示例检查通过。 |
| UE 编译及自动化 | ✅ | • 在本地 Windows 的隔离副本上，以修复提交 `885e2fc` 使用 UE 5.3.2 编译 `ProjectOneEditor Win64 Development`，退出码为 0。<br>• D3D12 首轮 21 项中 20 项通过（含 3 项带警告）、1 项失败、0 项跳过。<br>• InstanceProperties 2/2、InstanceResources 2/2、AssetIndex 3/3、P9 2/2、LayoutWriteback 2/2、P4 4/5、P6 5/5。<br>• P4 的 `SaveReloadAndLua` 首轮复现 `Brush.ImageSize.X` 校验失败，重启单独复跑 P4 后 5/5 通过。<br>• InstanceProperties 重启单独复跑仍为 2/2，原 `TargetWidget` 断言及 Designer 成员、显式 `null` 新回归通过，`RoundTrip` 的导出与回写各产生一条预期的 `INSTANCE_PROPERTY_SKIPPED`。<br>• 两次复跑均为 0 失败、0 跳过。<br>• 首轮自动化前后共享配置、索引和资源文件的 SHA-256 一致。<br>• 按第 1 节补跑的 8 个 Lua 5.4.4 和 6 个 Python 脚本均退出 0，资源索引脚本 13 项中 12 项通过、1 项因 Windows 符号链接权限跳过。 |
| 索引与严格预检 | ✅ | • 在隔离副本实际编译保存 `WBP_DenomButton`（父类 `InstanceAmountExample`，Button 下有 Designer 变量 `AmountLabel`），标记可复用后再次保存。<br>• 检查增量写入的 v2 索引，`--reusable --property Amount --assignable` 返回该按钮，`Amount` 的声明类为 `/Script/ProjectOne.InstanceAmountExample`。<br>• `TargetWidget` 和 `ClickSounds` 均收录且 `assignable=false`，给 `TargetWidget` 查询追加 `--assignable` 返回空数组。<br>• `AmountLabel` 和 `ReadOnlyAmount` 均未收录，原生 `AmountStyle` 只列 `Normal`、`Emphasis`。<br>• 重启并重载按钮后，正常金额预检通过。<br>• 显式设置 `TargetWidget` 为 `null` 或传入资源引用均报 `UNASSIGNABLE_INSTANCE_PROPERTY`，实际生成请求也在创建目标蓝图或导入纹理前被拒绝。<br>• int64 边界及非法输入由 `Preflight` 复验通过。<br>• 上轮 Blueprint Enum 内部名可用、显示名被拒绝的记录沿用。 |
| 生成、重载及显示 | ✅ | • 通过 `AutoBlueprint.GenerateFromFile` 生成示例，重启后在 Designer 和独立窗口 PIE 核对 1、5、10，组件默认值仍为 1。<br>• 空对象与省略均继承默认值。<br>• P9 两页和 Caption Named Slot 回归通过。<br>• 修改并编译组件默认值后，用新包重新生成得到 2、9、10。 |
| 资源与回写 | ✅ | • 实测贴图省略、null、别名分别继承、清空、指定。<br>• 回写保留 null，原生 Image 与实例共享一条贴图资源。<br>• UI 和 Surface 材质及实例可复用，纹理用于 AmountMaterial 被拒绝。<br>• 金额改为 8 保存选否，JSON 哈希和时间不变。<br>• 改为 9 保存选是，仅写入 9、10 两处覆盖，新包重生成通过。 |
| 部分成功与失败保护 | ✅ | • 英文关联回写、中文独立导出各弹一次汇总，均写入金额并只跳过 ClickSounds。<br>• 日志含蓝图、控件、字段、类型、原因和计数。<br>• 重生成后数组恢复默认，恢复默认数组后再保存时跳过计数为 0。<br>• 只读与 ProgressBar 造成整体失败，原 JSON 保持原样，独立导出失败无新文件。<br>• 首次绑定时包名不匹配被拒绝，明确指定导出目标并确认后可保存关联，生成仍使用导出目标包。 |

### 第三阶段 · 完整 Brush 与 FText

| 检查项 | 状态 | 结果 |
| --- | --- | --- |
| Windows 离线回归 | ✅ | • 在 HappyMY7 的 `62bd5f8` 隔离副本按第 1 节运行 8 个 Lua 5.4.4 和 7 个 Python 3.15.2 脚本，15 个进程均退出 0。<br>• 资源索引 13 项中 12 项通过，1 项因 Windows 禁止创建符号链接跳过。<br>• 新增 Brush/FText Schema 回归通过。<br>• 原始输出见 `Saved/IP3QA-20261228-044242/Offline.log`。 |
| UE 编译、字段清单与自动化 | ❎ | • UE 5.3.2 Win64 Development Editor 全量编译退出 0。<br>• 核对本机 `SlateBrush.h`、`SlateColor.h`、`BrushFields` 的 8 个 Brush、5 个 OutlineSettings 可编辑属性与 Designer/模板。<br>• D3D12 门槛 4/5，含 1 项带警告，1 失败、0 跳过。<br>• 逐组复验合计 35/36（含 4 项带警告），1 失败、0 跳过，各 UE 进程退出 0。<br>• InstanceProperties 4/5、InstanceResources 2/2、AssetIndex 3/3、LayoutWriteback 2/2、P2 4/4、P4 5/5、P5 4/4、P6 5/5、P8 2/2、P9 2/2、P10 2/2。<br>• Preflight、RoundTrip、BrushFields、Appearance 通过，RoundTrip 有两条预期 `ClickSounds` 跳过诊断。<br>• NativeAppearance 首轮、整组复跑以及重启单例均报 `WidgetStyle.Disabled.TintColor.SpecifiedColor.R` 无法还原。<br>• 记录见 `GateReport/index.json`、`GroupResults.json` 和 `Groups/NativeAppearance-Retry.log`。<br>• 本次补验在隔离副本全量编译退出 0，D3D12 原始 `NativeAppearance` 单例 0 通过、1 失败、0 跳过、0 警告，UE 进程退出 0。<br>• 另用只读观测夹具独立运行 3 次，3 次均复现原保真断言失败。<br>• 禁用态 Brush TintColor 导出前为 `UseColor_ColorTable` / `Panel`，原始 `SpecifiedColor` RGBA 为 `[2.80259693e-45,0,1,1]`，解析后 RGBA 为 `[0.0176419541,0.0176419541,0.0176419541,1]`。<br>• 导出 JSON 写出解析后的数值数组，重建后规则变为 `UseColor_Specified`、无色表项，原始和解析 RGBA 均为该数值。<br>• 证据见 `Saved/IP3-Supp-20261228-070841/NativeAppearanceReport/index.json`、`NativeAppearance.log` 及 `Tint-{1,2,3}.{Input,Export,Report}.json`。<br>• 色表补丁复验基于 `62bd5f8`。Library 文件 16,134 字节，SHA-256 与交付值一致，补丁的 5 个文件只应用于隔离副本。<br>• UE 5.3.2 Win64 Development Editor 补丁构建失败，退出码 6。编译器报 C2248，`BrushValue.cpp:221` 访问本机 `SlateColor.h:243` 中的私有成员 `FSlateColor::ColorTableId`。见 `Saved/IP3-RoundedBox-20261228/Final/Build.log` 和 `Patch-Compile-Failure.txt`。<br>• 补丁版编辑器未产出，D3D12 NativeAppearance、BrushColorIdentity、InstanceProperties、LayoutWriteback、P4 均未执行。<br>• 补丁版 JSON 是否保留 `{"color_table":"Panel"}`、重建是否继续引用 Panel、同 RGBA 固定色是否被拒绝，均待正常构建后复验。原断言保留。<br>• v2 补丁在干净的 `62bd5f8` 隔离副本验证。Library 文件 36,339 字节、SHA-256 与交付值一致，补丁范围 9 个文件。见 `Saved/IP3-BrushColorIdentity-v2-20261228/Patch-Verified.txt`。<br>• ✅ 复测通过 UE 5.3.2 Win64 Development Editor 编译退出 0，v1 的 C2248 未再出现。见 `Saved/IP3-BrushColorIdentity-v2-20261228/Build.log`。<br>• ✅ 复测通过 D3D12 的 NativeAppearance、BrushColorIdentity 各通过 1 项，各进程退出 0，合计 0 失败、0 跳过、0 项带警告。见 `Saved/IP3-BrushColorIdentity-v2-20261228/Targeted-Summary.json` 和两组原始报告。<br>• ✅ 复测通过 原断言与新增断言通过。内存导出保留 {"color_table":"Panel"}，相同 RGBA 的固定色替换被保真比较拒绝。<br>• **整项仍未通过。保存重载丢失 Panel 身份，详见下一项。本轮仅跑两项专项，其余 v2 自动化组未复跑。** |
| 默认继承、资源、Brush 视觉和尺寸 | ❎ | • 真实保存可复用 `WBP_DenomButton` 后查询索引，`AmountBrush` 和 `AmountTitle` 都可赋值。<br>• 通过 Lua 入口生成样例，重启重载验证 Header 400×80/12、12、4、4/宽 2，组件 `RoundedBox`、`FixedRadius`、四角 8 和原描边色保留，宽度 3。<br>• 换 UI 材质、换 400×160 贴图、清空资源均保留 200×80，显式覆盖为 320×96。<br>• Designer/PIE 中核对面额 5 和画刷，贴图及清空变体可见圆角和描边，`MI_Panel` 填充可见但未确认预期描边颜色及 Header 圆角，故视觉项未验收通过。<br>• 10 个原生 Image/Border 绘制模式组合生成、导出并再生成成功，ListView/TreeView 新旧背景单独往返、并用拒绝。<br>• 原生按钮色表禁用态往返失败见上一项。<br>• 错误材质域、错误/不存在/未注册表、缺 Key、混合文本、非法颜色与描边共 8 种提交均在预检拒绝，未生成蓝图或导入待处理 PNG。<br>• 证据见 `Fixture.log`、`RoundTrip.log`、`Final-VisualAndFields.log` 及 `Final-PIE-*.png`。<br>• 本次补验在 HappyMY7 开启 MXC 后，用 Computer Use 在可见的 UE Designer 中分别打开 UE 原生属性独立赋值参照和 AutoBlueprint 布局生成样本。<br>• 两者 `FSlateBrush` 反射比较一致，使用同一个 UI 域 `MI_Panel`，尺寸 400×80、`RoundedBox`、`FixedRadius`、四角 24/18/12/6、红色描边宽 4。<br>• 两张实际窗口截图均显示同样的青色直角矩形，红色描边均不可见，预期圆角描边仍未通过。<br>• Designer 的 Brush 手配粘贴未生效，原生参照由隔离夹具的 `UImage::SetBrush` 赋值，Designer 手配路径仍待验收。<br>• 证据见 `Saved/IP3-Supp-20261228-070841/Designer-BrushParameters.txt`、`Designer-NativeReference.png` 和 `Designer-Layout.png`。<br>• 已核验 MXC 恢复关闭并重启，恢复后 Computer Use 读取同一窗口再次超时，见 `MXC-Restart.log` 和 `Designer-ComputerUse.txt`。<br>• 本机 UE 5.3.2 的 `SlateRHIRenderingPolicy.cpp:1574–1577` 明确将 UI 材质的 RoundedBox 回退到 Default 像素着色器。贴图和纯色走 Slate 的 RoundedBox 着色器。见 `Saved/IP3-RoundedBox-20261228/UE-Source-Evidence.txt`。<br>• UI 材质验收材质引用、圆角与描边字段的保存重载，以及渲染和原生控件一致。内置圆角和描边的可见性用纯色或贴图 Brush 验收。<br>• 本轮以原基线在真实 Designer 与 D3D12 PIE 做同屏对照。每对为 310×92、RoundedBox、FixedRadius、四角 30/24/18/12、红色描边宽 7。见 `Saved/IP3-RoundedBox-20261228/Final/Designer-Live.png` 和 `Saved/IP3-RoundedBox-20261228/Final/PIE-Live.png`。<br>• ✅ 复测通过 纯色与 T_Checker 贴图的原生件和布局生成件均显示圆角及红色描边，两组正向对照通过。<br>• 同一 UI 域 MI_Panel 的两件均显示青色直角，红色描边均不可见。该现象符合 UE 5.3.2 材质着色器的原生限制。<br>• ✅ 复测通过 在实际 Designer 的 Details 手动将独立贴图从 Image 改为 Rounded Box，出现红色圆角描边；保存并重启 UE 后仍与布局生成件一致。见 `Saved/IP3-RoundedBox-20261228/Final/BrushFields-AfterGUI.txt`。<br>• ✅ 复测通过 重新加载后的纯色、贴图、材质和手配贴图反射对照均一致。见 `Saved/IP3-RoundedBox-20261228/Final/BrushFields-PIE.txt` 与 `Saved/IP3-RoundedBox-20261228/Final/Visual-PIE-Editor.log`。<br>• 圆角与描边的视觉子项已通过。整项仍保留未通过，原生按钮禁用态色表往返尚待修复补丁成功编译并复验。<br>• 取证完成后 MXC 已恢复关闭且 ChatGPT 已重启。见 `Saved/IP3-RoundedBox-20261228/Final/MXC-Restart.log`。<br>• **v2 持久化补验失败。临时 WBP 使用原生按钮禁用态与复用组件类默认 AmountBrush，核对 Tint、描边色和生产导出的表项。共检查 26 次，10 次保留了 `Panel` 引用，16 次丢失了原来的 `Panel` 引用。见 `Saved/IP3-BrushColorIdentity-v2-20261228/Persistence-Summary.json`。**<br>• **首次变化在编译后、保存前。原生按钮设计模板两色仍为 Panel，生成类树中的 Tint 已成为 Select，描边表项无法识别。保存完成后，已加载的设计模板及组件默认值仍为 Panel。见 `Saved/IP3-BrushColorIdentity-v2-20261228/Panel-SaveReload.json`。**<br>• **确认旧资产对象已卸载，再从同一包加载。按钮设计模板和生成类均为 Select／未知描边表项，按钮画刷导出被拒绝。组件的 Tint、描边表项都变为 Black，重新导出均写出 Black。**<br>• **冷启动进程确认资产起初未加载。重开同一包后，按钮 Tint 为 SelectInactive、描边表项仍无法识别，组件两色仍为 Black。见 `Saved/IP3-BrushColorIdentity-v2-20261228/Panel-Cold.json`。**<br>• **保存／卸载进程写完观察报告后，在退出阶段的资产索引 Flush 出现访问冲突，进程退出 3。冷启动进程退出 0。见 `Saved/IP3-BrushColorIdentity-v2-20261228/Panel-SaveReload.log` 和 `Saved/IP3-BrushColorIdentity-v2-20261228/Panel-Cold.log`。**<br>• **本轮沿用已通过的圆角描边视觉结论。整项仍未通过，待色表身份在蓝图编译、保存重载和冷启动全部保留后复验。** |
| FText 身份、跨包往返与中英文 | ✅ | • 第 4.3 节夹具的 `ST_UI` 中 Confirm、Accept 源文均为“确认”。<br>• 临时编译并加载英文 locres，同一 PIE 实例实际显示过两处“确认”，也实际显示了 `Confirm`、`Accept` 与 `Confirm purchase`。<br>• 在编辑态分别验证关联回写、中英文独立导出和新包再生成。<br>• 落盘保留 `ST_UI` 路径及正确 Key，显式 `Shop/ConfirmPurchase` 源文为“确认购买”，导出不含旧包命名空间，重生成获得新包命名空间。<br>• 空字符串和 `U_本班得分` 往返，`ST_UI.uasset` 三次 SHA-256 一致。<br>• 先在同一进程加载另一份测试 locres 的组合实测曾未显示预期语言，单独新进程的 PIE 双语以及重启后带真实英文显示的独立导出均通过。<br>• 保留 `Supplement.log`、`Final-VisualAndFields.log`、`Fresh-PIE.log`、`IdentityAndResourceChecks.json` 和新鲜进程中英文截图。 |
| 回写、导出、失败保护及清理 | ✅ | • 实际保存关联蓝图，向保存监听器返回 No 时原 JSON 字节一致，返回 Yes 后写入描边宽度。<br>• 关联回写与无关联独立导出均能以新包再生成，同一 `MI_Panel` 与 `ST_UI` 各声明一次，改宽度仅写宽度，清空资源保留 `null`。<br>• 只读文件、ProgressBar 和未保存资源保护通过，失败保持原布局或无导出文件。<br>• 已核验原项目 22 个受保护文件的 SHA-256 和原 Git 改动，已清理本轮两个隔离副本及临时资产，保留备份、98 份生成报告及日志。<br>• 证据见 `Modal.log`、`BoundAfterModalYes.json`、`ClearExport.json`、`PlainAndWidth.json`、`Original-After.json` 和 `Cleanup.json`。 |
| P4、P7、P9 视觉回归及 NullRHI 数据 | ✅ | • D3D12 实际 Designer 与 PIE 取证，运行视口 882×460、DPI 0.444，字体 Roboto 和 DroidSansFallback。<br>• P4 在 960×640 核对中文、图片、九宫格及按钮四态。<br>• P7 核对面额/确认可按与商品禁用，1024×1536、1080×1920 两张 PIE 截图与第三阶段前 `86d8d30` 对应式样 SHA-256 一致，标题与计时重叠在基线也存在。<br>• P9 两页 Caption 分别正确。<br>• 首轮测试夹具未得到点击计数且结算脚本路径未随交付，使用仓库 `Page.lua` 并经 Slate 按钮模拟点击复跑，分别显示 2 和 1。<br>• P4 首轮 D3D12 5/5，独立 NullRHI 5/5（均退出 0、0 跳过），8×8 贴图 Brush 序列化重载断言通过，本轮未复现 `Brush.ImageSize.X`。<br>• 证据见 `Visual.log`、`Fresh-PIE.log`、`P7-PixelComparison.json`、`Groups/P4-NullRHI.log` 与 `Final-PIE-*.png`。 |

#### 第三阶段方案 A 补验（HappyMY7，2026-12-29）

原表保留调整前的结果。原生缺陷由未加载插件的 PanelProbe 独立复现，见 BugWall 第 9 项。现在验收拒绝显式色表和文件保护，不再要求保存色表引用。

- ✅ 复测通过 UE 5.3.2 Win64 Development Editor 与 UnLua 2.3.6。新增测试首轮变量 Edited 重名，改名后编译退出 0。隔离目录 `AB53A` 的 build.txt、offline.txt 记录构建及 Python 7、Lua 8 个脚本全部通过。
- ✅ 复测通过 D3D12 37 项，33 项无警告，4 项带警告，0 失败、0 未运行，进程退出 0。InstanceProperties 6、InstanceResources 2、AssetIndex 3、LayoutWriteback 2，P2/P4/P5/P6/P8/P9/P10 分别 4/5/4/5/2/2/2。见 `Saved/ReportFinal/index.json`、`runFinal.log`。
- ✅ 复测通过 原生按钮默认及只改 Normal 可往返。显式 Tint、描边、组件引用被拒绝，PNG 与目标包未创建。回写拒绝前后直接比较整个字节数组，含已删除控件的旧配置保持原样，独立导出无文件。
- ✅ 复测通过 隔离探针 SaveA.log、ColdA.log。固定红色、HDR 描边、Foreground、SubduedForeground、UseStyle 在按钮模板及生成树保存、卸载重载和另一进程冷启动后均符合预期。
- 开发复测未重做手工弹窗、Designer/PIE 视觉与中英文切换，当时未复现旧 Flush 崩溃。后续本地结果见下方。

#### 第三阶段方案 A · HappyMY7 本地验收结论（2026-12-29）

取消 Slate 色表引用支持的本地验收通过。核心测试和可见编辑器补验均使用 UE 5.3.2 Win64 Development Editor 隔离副本，测试提交为远端 `145bf495dd5adda32b91c472fbf1ec822438c5b9`，包含实现提交 `41c2757`。上面的表格与开发复测记录保留原有结论。保存探针的 UE 退出异常见下文。

**编译、自动化与保存重载**

- ✅ 复测通过 Win64 Development Editor 编译退出 0。见 [Build-Console.log](../../../Saved/IP3-SlateColor-SchemeA-Core/Build-Console.log)。
- ✅ 复测通过 8 个 Lua、7 个 Python 离线脚本的进程均退出 0。资源索引用例 12/13 通过，1 项因 Windows 禁止创建符号链接跳过。见 [Offline.log](../../../Saved/IP3-SlateColor-SchemeA-Core/Offline.log)。
- ✅ 复测通过 本地 D3D12 专项共 13/13 通过。InstanceProperties 6、LayoutWriteback 2、P4 5，其中 3 项带警告，0 失败、0 跳过，3 个 UE 进程均退出 0。见 [D3D12-Summary.json](../../../Saved/IP3-SlateColor-SchemeA-Core/D3D12-Summary.json)。
- ✅ 复测通过 固定 RGBA（含 HDR）、`Foreground`、`SubduedForeground` 和 `UseStyle` 在保存前、保存后、卸载重载和冷启动后的 40 次字段检查均符合预期。冷启动进程退出 0。见 [Core-Checks-Summary.json](../../../Saved/IP3-SlateColor-SchemeA-Core/Core-Checks-Summary.json)。
- **保存和卸载重载探针的退出检查未通过。字段报告已写完，UE 退出时在资产索引 `FAssetIndexListener::Flush` 中触发访问冲突，进程退出码为 3。见 [Core-Process-Results.json](../../../Saved/IP3-SlateColor-SchemeA-Core/Core-Process-Results.json) 和 [Shutdown-Crash-Stack.json](../../../Saved/IP3-SlateColor-SchemeA-Core/Shutdown-Crash-Stack.json)。**

**预检、回写与独立导出**

- ✅ 复测通过 Image、Button 和复用组件的 Tint、描边各用 `Panel` 和未知色表项测试，共 12/12 在预检和实际生成时返回 `UNSUPPORTED_COLOR_TABLE`。诊断指出控件和字段，待导入贴图和目标蓝图均未创建。见 [Core-Checks-Summary.json](../../../Saved/IP3-SlateColor-SchemeA-Core/Core-Checks-Summary.json)。
- ✅ 复测通过 A1 固定 RGBA 回写。实际保存后选「否」，原 JSON 字节不变。再次保存选「是」，目标颜色写为 `[0,1,0,1]`。见 [Editor.log](../../../Saved/IP3-SchemeA-Visual-QA/Evidence/Editor.log) 和 [Files.txt](../../../Saved/IP3-SchemeA-Visual-QA/Evidence/Files.txt)。
- ✅ 复测通过 A2 旧 JSON 仍含色表引用时，即使已在 Designer 删除对应控件，选「是」仍弹出「蓝图已保存；JSON 未更新」。原 JSON 的 SHA-256 相同，重开蓝图后保留了新标题和删除操作。见 [拒绝弹窗](../../../Saved/IP3-SchemeA-Visual-QA/Evidence/A2-rejected.png) 和 [Files.txt](../../../Saved/IP3-SchemeA-Visual-QA/Evidence/Files.txt)。
- ✅ 复测通过 A3 回写。蓝图 `BTN_Panel` 的禁用态颜色在操作前确认为 `UseColor_ColorTable / Panel`。实际保存蓝图并确认回写后，弹窗指出 `style.disabled.tint` 不支持色表引用，原 JSON 的 SHA-256 相同。见 [Followup-Editor.log](../../../Saved/IP3-SchemeA-Visual-QA/Evidence/Followup-Editor.log) 和 [Followup-A3-Hashes.txt](../../../Saved/IP3-SchemeA-Visual-QA/Evidence/Followup-A3-Hashes.txt)。
- ✅ 复测通过 A3 独立导出。未关联蓝图的同一颜色字段也被拒绝，目标 JSON 和目标蓝图包均未创建。见 [导出拒绝截图](<../../../Saved/IP3-SchemeA-Visual-QA/Evidence/屏幕截图 2026-12-29 170646.png>) 和 [文件检查截图](../../../Saved/IP3-SchemeA-Visual-QA/Evidence/Followup-A3-Absence.png)。
- ✅ 复测通过 TextBlock 的 `ColorAndOpacity` 使用真实 `Panel` 引用时，独立导出报 `UNSUPPORTED_COLOR_TABLE`，目标 JSON 未创建。见 [Core-Checks-Summary.json](../../../Saved/IP3-SlateColor-SchemeA-Core/Core-Checks-Summary.json)。

**Designer、PIE 与 FText**

- ✅ 复测通过 B1 在 Designer 和 D3D12 PIE 实际显示面额 5。原生与布局生成的 `MI_Panel` 标头均显示为青色直角、无内置描边，符合 UE 5.3.2 的材质画刷表现。两边 Brush 都记录为 400×80、四角 12/12/4/4、描边宽 2。见 [生成标头](<../../../Saved/IP3-SchemeA-Visual-QA/Evidence/屏幕截图 2026-12-29 170442.png>)、[原生标头](<../../../Saved/IP3-SchemeA-Visual-QA/Evidence/屏幕截图 2026-12-29 170446.png>) 和 [Followup-Editor.log](../../../Saved/IP3-SchemeA-Visual-QA/Evidence/Followup-Editor.log)。
- ✅ 复测通过 B1 换 400×160 贴图和清空资源后，实例 Brush 均保留 200×80。显式 `image_size` 覆盖为 320×96。三个变体均可见红色圆角描边，日志核对四角均为 8、描边宽 3。见 [贴图](<../../../Saved/IP3-SchemeA-Visual-QA/Evidence/屏幕截图 2026-12-29 170451.png>)、[清空](<../../../Saved/IP3-SchemeA-Visual-QA/Evidence/屏幕截图 2026-12-29 170455.png>) 和 [显式尺寸](<../../../Saved/IP3-SchemeA-Visual-QA/Evidence/屏幕截图 2026-12-29 170459.png>)。
- ✅ 复测通过 B2 P4 的 Designer 中显示文字、图片和九宫格。PIE 的正常、悬停、按下、禁用四态可区分。首次未抓到按下态，补拍后确认。见 [Designer 截图](../../../Saved/IP3-SchemeA-Visual-QA/Evidence/B2-Designer.png) 和 [按下态补拍](../../../Saved/IP3-SchemeA-Visual-QA/Evidence/B2-Pressed.png)。
- ✅ 复测通过 B3 P7 已扫面包按钮的布局 `is_enabled: false` 生效，PIE 中 `BTN_ProductPreview` 的 `GetIsEnabled()` 为 `false`。见 [Followup-Editor.log](../../../Saved/IP3-SchemeA-Visual-QA/Evidence/Followup-Editor.log) 的 `P7 product enabled=false`。
- ✅ 复测通过 B4 P9 两页复用同一个 `WBP_Confirm`，Designer 中的文字分别为 `Confirm` 和 `Confirm settlement`。同一次 PIE 的截图依次清楚显示计数 0/0、2/0、2/1，日志核对初始和最终计数。见 [中间计数截图](<../../../Saved/IP3-SchemeA-Visual-QA/Evidence/屏幕截图 2026-12-29 170408.png>) 和 [Followup-Editor.log](../../../Saved/IP3-SchemeA-Visual-QA/Evidence/Followup-Editor.log)。
- ✅ 复测通过 B5 PIE 实际加载中英文译文。中文显示两处「确认」及「确认购买」，英文分别显示 `Confirm`、`Accept` 和 `Confirm purchase`。见 [中文截图](<../../../Saved/IP3-SchemeA-Visual-QA/Evidence/屏幕截图 2026-12-29 170426.png>) 和 [英文截图](<../../../Saved/IP3-SchemeA-Visual-QA/Evidence/屏幕截图 2026-12-29 170435.png>)。
- ✅ 复测通过 B5 两份独立导出的 JSON 只有目标包路径不同。两份均保留 `ST_UI` 路径、`TableTitle` 的 `Confirm`、`AmountTitle` 的 `Accept`，以及 `Shop / ConfirmPurchase` 的源文「确认购买」。见 [中文导出](../../../Saved/IP3-SchemeA-Visual-QA/Evidence/Inputs/Followup/ip3_bilingual_zh.layout.json) 和 [英文导出](../../../Saved/IP3-SchemeA-Visual-QA/Evidence/Inputs/Followup/ip3_bilingual_en.layout.json)。

### 第四阶段 · 用户维护

由用户按实际验收填写提交、环境、操作、结果和证据。

#### 4.1 类型描述及索引

#### 4.2 结构体

#### 4.3 容器

#### 4.4 类引用

#### 4.5 综合回归
