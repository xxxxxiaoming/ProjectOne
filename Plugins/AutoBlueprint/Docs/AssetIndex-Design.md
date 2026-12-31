# AutoBlueprint 资源索引实现方案

适用 UE 5.3.2 Win64 Editor、UnLua 2.3.6。第一阶段已通过本地验收，第二阶段已实现，等待 UE 本地验证。进度见[验证记录第 5 节](AssetIndex-Validation.md#5-检查记录与本地验收)。交付顺序和验收场景见[实现计划](AssetIndex-Plan.md)。

## 1. AI 如何复用项目资产

GUI 设计师或上游 Agent 已备好设计稿和 PNG。编写布局的 Agent 先找能复用的 Widget Blueprint，再为剩余控件查找贴图。例如两个页面共用 P9 的确认按钮时，两个 `UserWidget` 节点引用同一个生成类，各自创建实例，沿用组件已有的交互和 UnLua 逻辑。无需在各页重新拼装按钮内部的控件。

| 参与者 | 职责 |
| --- | --- |
| 开发者 | 决定哪些组件允许复用，维护描述和标签。提交索引前核对资产、预览图和 Git LFS，确保团队能取得对应资源。 |
| AutoBlueprint Editor | 根据成功保存的资产更新索引，提供重建、清理和组件管理。生成前继续校验实际引用、类型、依赖和目标冲突。 |
| Python 查询工具 | 离线读取共享索引，返回匹配记录。允许只有索引、没有 UE 或本地 `.uasset` 的环境使用。 |
| UI Blueprint Agent | 信任共享索引，结合源图、预览图、业务模块和用途选择候选。无法可靠消除歧义时询问用户。将选择写入 `layout.json`。 |

**第一阶段**交付通用机制、Texture2D 索引和离线查询。**第二阶段**扩展到 Widget Blueprint、预览图和布局描述双向同步。第一阶段仍可使用已有 P9 类引用能力。

### 编辑器语言

资源索引与 Layout Writeback 的功能说明、菜单、工具提示、按钮、确认框、结果与错误提示跟随 UE Editor 的显示语言。中文环境显示简体中文文案，英文及其他环境显示英文。切换后重新打开菜单或对话框即可使用当前语言。此约定同样适用于第二阶段的标记、取消标记、编辑组件描述和刷新预览。保留用户填写的组件描述、标签、路径、控件名和诊断码原文。语言切换不改变索引、布局或资产内容。

4.1 引入 [AssetIndex v3 公共类型定义](AssetIndex-v3.md)。新建索引及确认完整重建写 v3，已有 v1、v2 在确认重建前增量写入 v2。IndexReflection 从已保存组件提取类型和独立默认值，IndexTypes 检查引用并按组件保留所需定义。不同组件对同一路径给出冲突定义时拒绝发布，请先保存相关组件并完整重建。Python 查询默认展开结构体，--raw 查看原始记录。复杂属性仍不可通过布局赋值。

UE 5.3.2 的 StructureEditorUtils.cpp 中，OnStructureChanged 调用 CompileStructure 后标记包已修改。只检查组件包会漏掉内存中已重编译的蓝图结构体。重建和增量采集沿引用逐层检查结构体包，遇到未保存定义时提示路径，保留原记录。Save All 中组件先保存时，下一次正常 Tick 用弱引用重试一次。退出时只写已采集的数据，未完成的依赖请保存后重建。

清理最后一次确认后重新等待扫描、核对配置和文件、复查所选路径，并从保留记录重算公共类型。恢复的范围内资产或变化的删除列表会使本次确认失效，重新预览。清理只操作索引。

## 2. 文件、目录与数据契约

| 项目相对路径 | 用途 |
| --- | --- |
| `Config/DefaultGame.ini` | 通过 `UDeveloperSettings` 在 Project Settings 中维护项目级目录白名单、黑名单，随 Git 共享。 |
| `UIBlueprintResources/AssetIndex.json` | 项目共用索引，由 Git 管理。第一次实际写入时创建目录及文件。 |
| `UIBlueprintResources/Previews/` | 组件预览 PNG，按去掉 `/Game/` 的包路径分目录，随 Git 共享，沿用图片 LFS 规则。 |
| `UIBlueprintLayouts/` | 布局输入及用户确认的回写文件。登记、重建和清理索引均不改写布局。 |
| `Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py` | 项目根目录可调用的 Python 3 标准库查询工具。 |

### 2.1 索引示例

以下示例展示两个阶段的最终文件结构。假设 P7 银色键帽刚从仓库内这份 PNG 导入并保存，P9 确认按钮已由开发者标记可复用。示例不表示这些资产已提交。

```json
{
  "version": 1,
  "assets": {
    "/Game/UI/AutoBlueprintTests/P7Cashier/Textures/T_Cashier_DenomKey.T_Cashier_DenomKey": {
      "name": "T_Cashier_DenomKey",
      "object_path": "/Game/UI/AutoBlueprintTests/P7Cashier/Textures/T_Cashier_DenomKey.T_Cashier_DenomKey",
      "type": "Texture2D",
      "properties": {
        "source_file": "Content/UI/Textures/T_Cashier_DenomKey.png",
        "source_hash": "10ce7ee28d0ec66abc46e1d3028673f9",
        "hash_algorithm": "MD5",
        "width": 786,
        "height": 292
      }
    },
    "/Game/UI/AutoBlueprintTests/P9/WBP_Confirm.WBP_Confirm": {
      "name": "WBP_Confirm",
      "object_path": "/Game/UI/AutoBlueprintTests/P9/WBP_Confirm.WBP_Confirm",
      "type": "WidgetBlueprint",
      "is_reusable": true,
      "properties": {
        "class_path": "/Game/UI/AutoBlueprintTests/P9/WBP_Confirm.WBP_Confirm_C",
        "description": "通用确认按钮，可通过 Caption 插槽替换默认内容。",
        "tags": ["Button", "Confirm"],
        "preview_file": "UIBlueprintResources/Previews/UI/AutoBlueprintTests/P9/WBP_Confirm.png",
        "design_size": {"width": 440, "height": 200},
        "named_slots": ["Caption"],
        "exposed_properties": {}
      }
    }
  }
}
```

- 索引 `version` 独立于布局 `schema_version`。两阶段共用同一文件，第二阶段保留第一阶段的纹理记录。
- 唯一键是完整资产对象路径，必须与记录内的 `object_path` 一致。允许同名资产。布局里的 `denom_key` 等别名只在该布局内有效。
- `properties` 按类型扩展。文件路径统一为项目相对路径，使用 `/`，不提交个人机器的绝对路径。资产、字段和无序集合稳定排序，采用固定 UTF-8 格式。相同数据不重写文件，不写入扫描时间等易变信息。

### 2.2 收录范围

在 Project Settings → Plugins → AutoBlueprint 中配置一个或多个 `/Game` 下的 UE 包目录，默认包含 `/Game/UI/`。每行一个目录，点击「应用目录设置」保存。按完整目录段递归匹配，排除优先。例如 `/Game/UI/` 不匹配 `/Game/UIBackup/`。增量登记和重建共用相同规则。隔离自动化测试产生的临时资产，包括测试结束后仍留在磁盘的资产。保留 P7、P9 人工验收样例的收录能力。

| 情况 | 行为 |
| --- | --- |
| 开发者在设置中主动缩小范围 | 应用前按目录列出受影响条数和总数。一次确认后应用配置并移除对应索引记录，无需逐条勾选。取消则保留原配置和索引。 |
| 通过 Git 收到新配置 | 后续收集遵守新范围。启动、普通保存和重建均不因配置同步自动删记录。需要清理时由开发者显式确认。 |
| 范围内的资产本机找不到 | 重建中列出并保留。同步分支和 LFS 后，才由用户单独选择清理。 |
| 开发者主动扩大范围 | 配置保存成功后弹出「立即重建 / 稍后处理」。立即重建进入现有差异预览，仍需确认才写索引。稍后、关窗或取消预览均保留已保存的配置。 |
| 仅调整顺序、重复包含子目录或通过 Git 同步配置 | 不提示重建。移除排除项时，只有实际恢复收录的目录才触发提示。 |

一次编辑同时缩小和扩大范围时，先确认移除，应用成功后再询问是否补齐新增目录。选择稍后不会撤销已确认的移除。

上述清理只删除索引条目，不删除 UE 资产、源图或人工配置。配置和索引是两个文件。应用部分失败时明确报告哪一步已完成，保留可恢复的数据，重新读取实际状态后再提示处理。

## 3. 第一阶段 · Texture2D

### 3.1 导入来源与尺寸

读取纹理的 `AssetImportData`，优先采用上次实际导入时保存的源文件相对路径及有效的 `FileHash`。首版使用 MD5 时，`source_hash` 为 32 位十六进制字符串，配套写入 `hash_algorithm`。只记录能可靠归属于同一次导入的路径与哈希。宽高记录可确认的正像素尺寸，平台尺寸无效时考虑 `GetImportedSize()`，不能取得时省略。

**历史导入哈希与当前文件哈希用途不同。** 例如按钮导入时为蓝色，之后磁盘上的 PNG 改为橙色。重建必须保留蓝色版本的导入哈希，Agent 比较当前橙色 PNG 时才会发现差异。重建不对当前 PNG 求值来补写历史哈希。

- 旧项目首次接入时，扫描已有资产即可。没有源图或可靠导入哈希也能登记资产。缺少可靠哈希时省略哈希与算法，不能据此推断已同步。
- 仅因本机缺文件或读取不到导入记录，不抹掉已知来源。确认发生新的导入后，按新记录更新，不能把上一次的哈希配给新的来源。
- 新纹理成功落盘后即可登记。后续 Widget 保存失败不撤销该纹理记录。索引写入失败也不改变纹理实际保存结果。

### 3.2 Agent 选择纹理

先按完整 `source_file` 查询，名称辅助。若有多条，结合模块、目录、命名、源图与用途判断，无法可靠决定才询问用户，不默认取第一条。

| 查询结果 | 写布局时的处理 |
| --- | --- |
| 唯一可信匹配 | 写入 `resources.<别名>.object_path`。Agent 本地没有 `.uasset` 也可引用。 |
| 同一路径，当前 PNG 与导入哈希不同 | 提醒用户贴图可能过期，等待处理。避免自动 Reimport 影响其他引用者。 |
| 不同路径，文件哈希相同 | 作为相同内容的候选，结合用途和纹理设置判断。 |
| 无可靠哈希 | 结合路径、名称与可取得的源图判断，保留同步状态未知这一事实。 |
| 索引可读且无合适候选 | 对已准备好的 PNG 写 `source_file` 和新的 `package_path`，沿用现有导入流程。 |

每个别名只采用一种声明。索引缺失或损坏时先报告查询失败，避免误判为全项目无匹配。实际生成仍走 UE 预检和 CreateOnly。生成原图、更新已有纹理和用索引批量改写布局均不在本功能内。

## 4. 共享的登记、重建与清理

### 4.1 保存通知与落盘

在 Editor 模块监听 `UPackage::PackageSavedWithContextEvent`，正常保存成功后收集符合范围和类型的资产。手动导入、插件导入、Reimport 和 Save All 共用这条路径。按对象路径合并同轮事件，退出模块时解除监听并处理待写记录。只导入到内存、保存失败、自动保存、Cook 和临时测试资产均不登记。索引服务不主动保存被观察的资产。

增量、重建、清理共用写入服务。读取最新索引，校验版本、结构及键值一致性，再合并变更。已有文件不可读、损坏、只读或版本不兼容时，提示路径和原因，保留原文件。内容变化时在同目录写临时文件，校验后复核原文件，再执行安全替换。首次创建也要防止覆盖并发创建的文件。失败时清理临时文件，独立报告错误，可重试保存或重建。

### 4.2 重建预览

1. 执行 `AutoBlueprint.RebuildAssetIndex`。等 Asset Registry 完成扫描，按配置枚举已落盘的资产。优先用 Registry 标签，需要时再读取资产的导入记录、Metadata 或生成类信息。避免把未保存编辑写入共享索引。
2. 展示新增、字段变化、本机未找到的数量与路径，更新项列出前后值。未能读取的资产单独提示，保留其已有记录。空扫描结果不会清空索引。
3. 首次建索引和后续重建都需要预览后再次确认。取消保留原文件字节，尚无文件时不创建。确认后仅合并新增和更新，不隐式删除。
4. 预览后若索引文件或目录配置变化，废弃旧差异，重新预览并再次确认。增量写入遇到外部变化时重新读取合并，不能用旧快照覆盖新文件。

资产移动或改名后，新路径可重新登记。旧记录进入独立的「清理失效索引」操作（`AutoBlueprint.CleanAssetIndex`）。列出本地缺失候选，用户显式选择并确认后只移除所选项。执行前复核状态，已恢复的资产不再清理。

### 退出时的末批更新

收到退出请求后，Ticker 留下待处理快照。OnEnginePreExit 先注销保存、编译、初始化及退出委托，取消 Ticker，清空预览请求。仅在游戏线程、UObject 可用且没有退出清理、GC 或保存操作时，按最新目录配置合并已捕获的快照，不查找蓝图或生成预览。停止监听后的保存不再入队。

Stop 可重复调用。若缺失提前通知或不满足安全条件，丢弃未处理快照并记录数量，保留已保存资产和已有索引。下次启动后预览并确认重建索引。配置无效或合并失败沿用原有诊断，模块卸载时不重试。

## 5. 第二阶段 · Widget Blueprint

### 5.1 组件管理

范围内已保存的 Widget Blueprint 均登记基础信息，默认 `is_reusable=false`。只有开发者明确标记后，Agent 才能将其作为自动复用候选。索引使用蓝图资产的 `object_path` 作键，布局的 `UserWidget.class_path` 使用其生成类路径（带 `_C`）。

在 Content Browser 已有的 AutoBlueprint 菜单中保留「导出布局 JSON」，增加「标记为可复用组件」「取消可复用标记」「编辑组件描述」「重新生成预览图」。编辑界面预填现有描述和标签，支持修改、清空、取消。应用后修改 Blueprint 包内的 Metadata，标记包为 Dirty，由用户保存。单独改描述或标签无需重新编译或渲染。描述最多 4096 字符。编辑框内每行一个标签，最多 128 个，每个最多 256 字符。

| Blueprint Metadata | 索引字段 | 来源 |
| --- | --- | --- |
| `AutoBlueprint.IsReusable` | `is_reusable` | 开发者手动标记，取消后退出自动复用候选 |
| `AutoBlueprint.Description` | `properties.description` | 布局初始值或人工编辑 |
| `AutoBlueprint.Tags` | `properties.tags` | 布局初始值或人工编辑，保留数组语义 |

索引可从保存后的 Metadata 重建。取消复用标记保留人工描述和标签。复制、移动、重命名时核对资产身份及实际 Metadata，防止旧路径或同名组件的预览误配。

### 5.2 布局与 Metadata 双向同步

第二阶段扩展 Schema v1 的 `asset` 对象。下面是布局片段，`description`（字符串）与 `tags`（字符串数组）均可省略。原有布局继续有效。布局不得设置 `is_reusable`。

```json
{
  "asset": {
    "package_path": "/Game/UI/AutoBlueprintTests/P9/WBP_Confirm",
    "description": "通用确认按钮，可通过 Caption 插槽替换默认内容。",
    "tags": ["Button", "Confirm"]
  }
}
```

| 操作 | 结果 |
| --- | --- |
| 从布局生成蓝图 | C++ 校验并解析可选字段，编译成功后、保存前写入 Metadata。缺字段就跳过，不依赖布局是否已绑定。 |
| 保存蓝图 | 保存成功后同步索引。已关联蓝图沿用手动保存后的确认弹窗，提示将同步描述和标签。 |
| 确认回写 | 在同一份候选文档中更新 `root`、`resources`、`asset.description` 和 `asset.tags`。保留绑定目标与设计尺寸。显式清空应能删除旧值。校验失败保留整份原文件。 |
| 拒绝或关闭回写弹窗 | 蓝图和索引仍反映已保存的修改，布局文件保持原样。 |
| 独立导出 | 读取当前 Metadata 写入新布局，继续执行新文件保护和目标包预检，不自动绑定源蓝图。 |

沿用[布局回写方案](LayoutWriteback-Design.md)中的所有者与跨包目标校验。索引服务不额外触发回写弹窗。描述和标签属于组件定义，不随父布局中的每个实例重复写入。

### 5.3 可复用组件详情与预览图

- 采集可用设计尺寸、对外开放的 Named Slot 名称、生成类路径和可编辑实例属性。遍历当前蓝图与项目自定义 Blueprint/C++ 父类，排除 UE 原生基础类、内部控件引用、只读、临时及禁止实例编辑的属性。
- `exposed_properties` 按属性名组织，记录类型、声明类、分类、可读的默认值和 Tooltip 描述。复杂类型只记录可可靠表达的信息。本次不开放 `instance_properties` 赋值，也不执行属性内容。
- 优先捕获 Designer 默认状态，使用临时预览实例和离屏渲染导出透明背景 PNG。验证 UE 5.3.2 的预览生命周期与资源释放，避免执行 UnLua 业务初始化。无法安全取得预览时跳过并提示。动态数据缺失时允许只显示默认外观。
- 预览使用临时 Editor 预览场景，初始化前设置 Designing，不启用 ExecutePreConstruct。优先采用 Designer 自定义尺寸，缺省时用 Slate 期望尺寸，等比缩小到最长边不超过 2048 像素。没有可用尺寸时跳过。项目自定义原生控件、动态列表、脚本绘制、属性绑定、生成类扩展、运行中的游戏 Lua 等无法安全预览的情况只登记信息，在 Output Log 说明跳过。预览不代表运行时数据和交互效果。
- 首次标记并保存、重新编译成功且保存成功、手动刷新、重建确认时发现缺图，均可生成预览。外部 Lua 修改、空保存、编译或保存失败、仅改描述或标签均不自动刷新。仅依赖贴图发生变化时可手动刷新。
- 仅对可复用组件生成预览。比较图像内容，未变化不改写。无渲染能力（含 `-NullRHI`）或渲染失败时继续登记，保留已有预览，首次无图可省略 `preview_file`。后续在有渲染能力的 Editor 中补生成。

## 6. 离线查询约定

在项目根目录调用。按条件组合筛选，标准输出为稳定排序的 JSON 结果数组。成功无匹配返回空数组，参数、读取或格式错误通过标准错误和非零退出码报告。工具只读，不依赖 UE、Git LFS 或本地资产，不写入或返回 `local_status`。

```bash
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --source Content/UI/Textures/T_Cashier_DenomKey.png
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --type Texture2D --name T_Cashier_DenomKey
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --hash 10ce7ee28d0ec66abc46e1d3028673f9
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --directory /Game/UI/AutoBlueprintTests/P7Cashier --type Texture2D
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --object-path /Game/UI/AutoBlueprintTests/P7Cashier/Textures/T_Cashier_DenomKey.T_Cashier_DenomKey
```

组件查询可叠加条件。`--reusable` 只返回已标记的蓝图，`--not-reusable` 只返回未标记的蓝图。未指定时保留所有匹配项。每个 `--tag` 都须精确匹配，`--description` 按子串忽略大小写，`--property` 精确匹配实例属性名。示例按钮只有 Caption 插槽，没有 CaptionText 实例属性，因此下面的属性查询应返回空数组。

```bash
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --directory /Game/UI/AutoBlueprintTests/P9 --type WidgetBlueprint --reusable
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --reusable --tag Button --description 确认
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --reusable --property CaptionText
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --object-path /Game/UI/AutoBlueprintTests/P9/WBP_Confirm.WBP_Confirm
```

第一阶段支持名称、类型、对象路径、包目录、完整源文件路径和哈希。第二阶段增加复用标记、标签、描述及按属性名检索，详情包含属性、插槽和预览图路径。Agent 可自行对已备好的 PNG 求哈希后查询。候选选择与是否询问用户由 Agent 负责。
