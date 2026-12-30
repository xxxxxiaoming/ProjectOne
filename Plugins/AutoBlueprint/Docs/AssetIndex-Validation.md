# AutoBlueprint 资源索引验证

目标环境为 UE 5.3.2 Win64 Development Editor、UnLua 2.3.6。第一阶段登记 Texture2D，第二阶段增加 Widget Blueprint。请在测试工作区操作，先记录现有索引、配置与测试资产的状态。第 5 节是唯一需要更新的验收记录。

## 1. 编译与自动化

关闭编辑器，重新编译 ProjectOneEditor 并启动。在项目根目录运行离线测试。

```sh
python Plugins/AutoBlueprint/Scripts/Tests/asset_index_test.py
python Plugins/AutoBlueprint/Scripts/Tests/p2_schema_test.py
```

在 UE Output Log 中逐组运行，等待上一组结束再开始下一组。另用 `-NullRHI` 运行 AssetIndex 和 P4.SaveReloadAndLua，核对导入尺寸。交互弹窗和视觉检查使用正常渲染。

```text
Automation RunTests AutoBlueprint.AssetIndex
Automation RunTests AutoBlueprint.P4
Automation RunTests AutoBlueprint.P5.NestedSaveReload
Automation RunTests AutoBlueprint.P6
Automation RunTests AutoBlueprint.LayoutWriteback
Automation RunTests AutoBlueprint.P9
```

- `Scope` 检查包含、排除、目录边界、临时资产和 P7/P9 样例。混合测试前后比较 `Config/DefaultGame.ini` 和 `UIBlueprintResources/AssetIndex.json`，后者原先不存在时仍应不存在。
- `StoreAndRebuild` 在 Saved 下的独立临时目录检查首次写入、重复写、同名资源、过期快照、历史哈希、空扫描、只读、损坏及未知版本。
- `P4.SaveReloadAndLua` 重新加载已导入的 PNG，核对项目相对路径、MD5 与 8 × 8 尺寸。再重建正式索引，P4、P5、P6 带随机 GUID 的测试目录均不应出现。

## 2. 接入已有项目和增量保存

1. 用已有贴图且无索引的测试工作区。打开 Project Settings → Plugins → AutoBlueprint。默认包含 `/Game/UI/`。在设置页点「重建资源索引」，或运行 `AutoBlueprint.RebuildAssetIndex`。核对新增数量与路径，取消不应创建文件。再次执行并确认，检查项目根目录的 `UIBlueprintResources/AssetIndex.json`。重建无需重新导入或保存资产，旧资产没有导入记录时允许缺少来源字段。
2. 再重建一次，预览无变更，确认后索引 SHA-256 和修改时间保持不变。PowerShell 可用 `Get-FileHash UIBlueprintResources/AssetIndex.json` 对比文件。检查 UE 资产、源图、布局均未被重建命令修改。
3. 在项目内创建测试 PNG 副本，用 Content Browser 导入到 `/Game/UI/IndexReview/`。仅在内存导入、自动保存、失败保存和 Cook 不登记。正常保存后等一次编辑器 Tick，再检查来源、历史 MD5、宽高和对象路径。批量导入两张并 Save All，检查两条记录。索引丢失时首次保存应创建文件。
4. 暂停对测试 PNG 的 Auto Reimport。修改原图但不重新导入，重建仍保留导入时的哈希。暂时移走 PNG 重建，已有来源保留。放回后手动 Reimport，正常保存后才更新哈希。没有有效历史 MD5 时不写 `source_hash` 和 `hash_algorithm`，项目外绝对路径不会写入。
5. 用插件导入测试布局，确认与手动导入采用相同字段。可在隔离目录中让 Widget 的目标目录被同名普通文件占用，贴图目标使用独立可写目录。确认贴图保存成功而后续 Widget 保存失败时，贴图记录仍保留。若预检提前拒绝了任务，该次不计入部分失败验证。

## 3. 多人协作、配置与异常

| 操作 | 预期 |
| --- | --- |
| 一行一个目录，增加包含目录，排除 `/Game/UI/IndexReview/`，点击应用 | 排除优先，按目录及总数预览。取消不改配置或索引。确认只移除此次超出范围的记录。重启检查配置，`/Game/UIBackup/` 不随 `/Game/UI/` 收录。 |
| 用 Git 同步一份缩小范围的配置 | 启动、普通保存、重建都保留范围外旧记录。可用清理入口单独移除。 |
| 在测试工作区模拟缺失两个资产，或移动、重命名资产 | 重建列出缺失项且保留旧记录。即使扫描为空也不清空。新路径可登记。无法读取但仍存在的包不能按缺失清理。 |
| 运行 `AutoBlueprint.CleanAssetIndex` | 默认不勾选。先取消，再勾选一项确认。只移除所选记录，保留实际资产。预览后恢复的资产不得被当成缺失删除。 |
| 重建预览打开时从外部修改索引或目录配置 | 点击确认后废弃旧预览，重新确认新差异。增量保存须合并其他人新增的记录。对变化的属性展示前后值。 |
| 临时将索引设为只读、损坏 JSON、重复键、未知版本或用 Win64 文件锁阻止替换 | 操作失败，有路径和原因。原文件不变，无遗留临时文件。普通贴图保存成功时在 Output Log 查索引警告，重启可加载贴图。恢复原文件后重试。 |

## 4. P7 复用、语言切换与清理

使用 [P7 布局](../../../UIBlueprintLayouts/p7_cashier.layout.json) 的副本 `UIBlueprintLayouts/index_p7.layout.json`。若贴图或蓝图已存在，先给副本的所有导入包和目标蓝图指定未使用的包名。保持源图路径。已有 P7 资产也可直接重建后查询。

```text
AutoBlueprint.GenerateFromFile UIBlueprintLayouts/index_p7.layout.json
```

在项目根目录运行以下命令。仓库当前银色键帽为 786 × 292。先按完整路径检索，同名或同哈希应返回所有匹配项。

```sh
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --source Content/UI/Textures/T_Cashier_DenomKey.png
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --type Texture2D --name T_Cashier_DenomKey --directory /Game/UI
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --hash 10ce7ee28d0ec66abc46e1d3028673f9
```

1. 将索引单独复制到没有 UE 和资产的目录，用 `--index <文件路径>` 指定副本。相同查询结果应一致。`--object-path` 可精确筛选。无匹配输出 `[]`，索引缺失或损坏应向 stderr 报错且退出码非零。
2. 再另存为 `index_p7_reuse.layout.json`，给蓝图换新包名。逐条把导入声明替换成选定的 `{"object_path":"完整对象路径"}`，保留局部别名。用同一生成命令指定新文件。报告中所有贴图均复用，贴图文件内容不变。检查收银界面外观。
3. 在 Editor Preferences → Region & Language 切换 English 和简体中文。分别重新打开索引设置、重建、清理，检查说明、按钮、确认及错误信息。检查 Content Browser 的导出菜单和悬停提示、导出表单、同名错误、`BindLayout` 文件选择和跨包确认。修改关联蓝图保存，确认提示和只读失败提示使用当前语言。控件名、路径和诊断码不翻译。操作样例见[布局回写验证](LayoutWriteback-Validation.md)。
4. 恢复 Auto Reimport 和文件属性。只删除本次创建的测试资产、布局副本和临时文件，按测试前备份恢复配置与索引，保留其他人的改动。正式使用时核对并一同提交共享索引、对应资产和配置。

### 4.1 第二阶段自动化与 P9 组件

重新执行第 1 节。`Scope` 新增范围扩大判定，`StoreAndRebuild` 新增混合索引读写。`AssetIndex.Preview` 在 Saved 临时目录检查 440 × 200 PNG 和相同像素不重写，在 `-NullRHI` 下检查不创建占位图。`P9.ReuseAfterReload` 检查重载后描述、标签、默认标记和 Caption 插槽。`LayoutWriteback.ExportNewLayout` 检查独立导出、重新生成和清空元数据。测试前后比较正式索引、预览目录和设置，均不应因自动化改变。

1. 将 [确认按钮](../Examples/p9_confirm.layout.json)、[收银页](../Examples/p9_cashier.layout.json)、[结算页](../Examples/p9_settlement.layout.json) 复制到 `UIBlueprintLayouts/`。若已生成过 P9，统一替换三个文件中的 P9 包目录及引用，使用新的测试路径。先生成按钮。

```text
AutoBlueprint.GenerateFromFile UIBlueprintLayouts/p9_confirm.layout.json
```

2. 等下一帧，检查索引中已有纹理仍在，按钮记录的 `is_reusable` 为 false，描述与两个标签与布局相同。右键单选蓝图，在 AutoBlueprint 菜单中标记为可复用组件并保存。弹窗选「否」，原布局不应改变。运行以下查询。

```sh
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --reusable --tag Button --description 确认
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --type WidgetBlueprint --not-reusable
```

3. 在首个结果列表中找到按钮，检查 `object_path` 指向资产、`class_path` 以 `_C` 结尾、尺寸为 440 × 200、`named_slots` 包含 Caption。确认两页都使用返回的同一生成类，再依次生成两个页面，按 [P9 验证](P9-Validation.md) 检查不同标题、实例和点击行为。
4. 修改描述和标签，每行一个，测试取消及应用。应用后包有未保存标记，索引仍为旧值。保存并拒绝回写，检查仅索引和蓝图更新。再改后保存并同意回写，检查只提示一次，布局同步两个字段。清空后确认旧字段消失。只读布局拒绝回写时已保存资产及索引仍更新。取消可复用标记后保存并重启，描述与标签应保留，复用查询不再返回该项。
5. 在范围内手建蓝图，设置描述和标签，保存后独立导出，核对没有导出 `is_reusable`。用含该标记或错误类型的布局测试验证拒绝。用测试索引重建，确认能从已保存蓝图恢复信息，未保存的编辑不进入结果。复制、移动、改名后检查实际 Metadata、新旧路径、预览及原绑定的所有者保护，旧索引单独清理。
6. 在项目原生父类和蓝图父类中分别准备实例可编辑变量。以 `CaptionText` 为例，标记并保存后用 `--reusable --property CaptionText` 查找，核对声明类、类型、分类、Tooltip 和可读的默认值。检查 UE 基础属性、内部控件引用、只读和临时变量被过滤。索引不执行实例赋值。

### 4.2 预览、目录设置与语言切换

| 操作 | 预期 |
| --- | --- |
| 正常渲染下首次标记并保存，检查 `preview_file`，然后手动刷新 | 透明背景 PNG 位于 `UIBlueprintResources/Previews/` 对应包目录，内容为 Designer 默认外观。相同像素不改文件时间。不同目录同名组件互不覆盖。 |
| 修改按钮外观并编译保存，随后仅改描述、标签或外部 Lua | 编译保存更新预览，单独修改说明或脚本不重绘。未保存、编译失败、无渲染能力或不安全的组件保留已有图，不启动游戏 Lua。 |
| 移走测试 PNG 后重建，先取消再确认 | 预览列出待补图项。取消不写文件，确认后在有渲染能力的编辑器补图。无图也能登记，检查 Output Log 的提示。 |
| 将白名单移除的目录重新加入，或解除有效排除 | 配置保存后询问。选「稍后处理」或关窗，未重新保存的旧资产暂不补录。选「立即重建」仍显示差异预览，取消不补录，确认后旧资产重新出现。 |
| 只改顺序、添加已包含的子目录、纯缩小或通过 Git 同步配置 | 不出现扩大提示。若同时移除和新增目录，先确认移除，再询问重建。 |
| 切换中英文 | 右键菜单、描述编辑、重建询问、回写提示及预览失败反馈随语言变化，用户数据和路径不翻译。 |

完成后清理本次生成的测试蓝图、布局副本及预览，恢复原索引与目录配置。保留原有资产。

### 4.3 保存后立即退出（待复验）

1. 在隔离副本编译 Win64 Development Editor，确认收录 /Game/UI/。逐组运行 AutoBlueprint.AssetIndex、AutoBlueprint.InstanceProperties 和 AutoBlueprint.LayoutWriteback。新增 Shutdown 用例直接调用独立监听器，写入 Saved/AutoBlueprint/Tests 下的临时索引，验证末批、重复停止及漏发通知。漏发时预期一条跳过更新警告。用例不广播全局退出事件。
2. 复跑第三阶段保存及卸载重载探针 20 次，逐次保存退出码、报告、日志及异常栈。另在同帧保存收录目录内的临时资产并立即请求正常退出，不等待 Ticker。至少一次日志须出现 AssetIndex OnEnginePreExit 且 pending 大于 0，否则未覆盖末批。正常退出码应为 0，无访问冲突或跳过警告。
3. 分别覆盖空队列、连续多资产、同一资产重复保存、贴图、材质、字符串表和可复用组件。冷启动前检查索引及字符串表文件，确认最后保存值、原无关记录和预览文件未被意外改写。冷启动后对照真实资产。普通编辑器等待 Tick 的保存仍应按原规则刷新预览。
4. 在隔离副本用无效目录配置重复保存退出，核对警告、原索引字节不变和正常退出。恢复配置，仅清理本轮临时资产与输出。记录各进程结果，不能仅凭字段报告判定通过。

### 4.4 v3 共享类型与迁移

4.1 的操作与预期结果见[实例属性验收第 4.4 节](WidgetInstanceProperties-Validation.md)。完整重建前先备份旧索引，若仍须使用旧版插件，请在隔离副本验证。旧版不能读取 v3。

## 5. 检查记录与本地验收

### 第一阶段 · Texture2D

| 检查项 | 状态 | 记录 |
| --- | --- | --- |
| 离线回归 | ✅ | 本地通过 8 个 Lua 和 5 个 Python 测试脚本。离线查询可独立运行，并返回同哈希的全部匹配项。 |
| UE 编译及自动化 | ✅ | UE 5.3.2 Win64 Development Editor 编译通过。D3D12 通过 15 项，`-NullRHI` 通过 3 项。核对 8 × 8 PNG 的项目相对路径、MD5 和尺寸，并确认自动化与正式索引隔离。 |
| 首次接入、增量及历史哈希 | ✅ | 首次重建登记 11 张贴图。Content Browser、批量保存和插件导入均登记预期字段，自动保存、失败保存和 Cook 均保留原索引。手动 Reimport 并保存后更新 MD5。Widget 保存失败时，已保存贴图的索引记录仍在。 |
| 配置、重建、清理和文件保护 | ✅ | 核对重启后的目录配置、缺失资产与空扫描、按项清理、过期预览刷新及并发记录合并。重建无差异时索引 SHA-256 和修改时间一致。只读、损坏 JSON、重复键、未知版本及 Win64 文件锁均保留索引原文件。 |
| P7 贴图复用 | ✅ | 查询银色键帽得到 786 × 292。新蓝图复用 11 张贴图，Designer 外观通过。重复生成返回 `ASSET_ALREADY_EXISTS`，贴图及蓝图的 SHA-256 一致。 |
| 编辑器中英文切换 | ✅ | 实查索引设置、重建、清理、导出菜单和悬停提示、导出表单、`BindLayout` 和跨包确认。整树回写及只读提示随当前语言显示，控件名、路径和诊断码保留原值。 |

### 第二阶段 · Widget Blueprint

| 检查项 | 状态 | 记录 |
| --- | --- | --- |
| 离线回归 | ✅ | 本地通过 8 个 Lua 和 5 个 Python 脚本。Python 使用 `-X utf8` 读取含中文的布局示例，混合索引查询和 Schema 校验通过。 |
| UE 编译及自动化 | ✅ | UE 5.3.2 Win64 Development Editor 编译通过。D3D12 通过 18 项，`-NullRHI` 通过 4 项。逐组核对共享索引、预览目录和配置与测试前一致。 |
| 登记、属性及 P9 复用 | ✅ | 手工和生成的蓝图均能登记。核对 P9 组件的 `_C` 生成类、440 × 200 尺寸及 Caption 槽位。原生与蓝图父类的实例属性均可查询。在真实 PIE 中触发按钮委托，两页标题正确，独立计数为 2 和 1。 |
| Metadata、回写和独立导出 | ✅ | 通过 UE 原生接口核对普通保存、同意及拒绝回写、清空、只读保护、独立导出、移动后绑定保护及重建。取消复用后重启仍保留描述和标签。桌面实测描述编辑取消后数据不变，应用后蓝图标记为未保存。保存蓝图后索引更新中英文描述与标签，拒绝回写后布局 JSON 保持原样。 |
| 预览图生命周期 | ✅ | 实测 440 × 200 透明 PNG、同名不同目录、相同像素不改写及外观修改后更新。未保存编辑、说明和 Lua 变化及不安全组件均保留已有图。重建取消保留缺图状态，确认后补图。NullRHI 自动化覆盖占位图保护。 |
| 收录范围扩大及中英文交互 | ✅ | 英文和简体中文的 Slate 自动化各通过 1 项，覆盖关闭询问、移除与新增的询问顺序，以及缩小、重排、已包含子目录和外部同步配置。桌面实测英文“稍后处理”保存目录设置，取消重建后索引保持原样。简体中文“立即重建”展示新增项，确认后已保存的蓝图补入索引。两种语言的右键菜单、描述表单及预览失败提示均已实查。 |

### 保存资产后退出 · 专项复验

2026-12-30，HappyMY7，UE 5.3.2 Win64 Development Editor。复验 BugWall 第 10 项，测试提交 25d9be4。证据位于 Saved/AutoBlueprintQA/AssetIndex/Shutdown/20261230-25d9be4/。

| 检查项 | 记录 |
| --- | --- |
| 编译及自动化 | ✅ 复测通过。Win64 Development Editor 编译退出 0。AssetIndex 4 项、InstanceProperties 6 项、LayoutWriteback 2 项全部通过。Shutdown 用例检查未收到退出通知时的预期警告。见 Evidence/Automation-Summary.json。 |
| 保存、卸载、重新加载并退出 | ✅ 复测通过。原复现流程运行 20 次，每次保存、卸载和重载都成功。退出时每次都有 1 条待写入记录，20 次都以 0 退出，日志中没有访问冲突或跳过写入警告。见 Evidence/Panel-Summary.json。 |
| 同一帧保存后退出及冷启动 | ✅ 复测通过。6 次保存在同一帧完成，退出时写入 4 条待更新记录。贴图和字符串表都保留最后一次保存的值。材质及可复用组件正确登记，原有无关记录和预览图保持原样。冷启动读回四种资产，普通保存仍能更新预览。没有待写入记录时退出码也是 0，索引文件保持原样。见 Logs/RealExit-Batch.log 第 1165 行和 Evidence/RealExit/Summary.json。 |
| 无效目录配置 | ✅ 复测通过。资源保存成功，编辑器提示索引目录配置无效并以 0 退出。已有索引的 SHA-256 一致，临时资源未被登记。见 Logs/RealExit-Invalid.log 第 1149 行。 |
