# Widget Instance Properties 开发计划

已确认 · 目标 UE 5.3.2 Win64 Development Editor、UnLua 2.3.6。分支 `feature_auto_blueprint_widget_instance_properties` 从合并 Asset Index 后的 `feature_auto_blueprint_plugin` 创建，基线 `33e0462`。具体协议见[实现方案](WidgetInstanceProperties-Design.md)。

## 1. 交付约定

四阶段共用本分支、设计、计划及[验收文档](WidgetInstanceProperties-Validation.md)。按阶段补充步骤、样例、清理方法和第 5 节验收表。用户仅维护第 5 节，状态以该节为准。

每阶段先读取远程实际 HEAD、适用的 AGENTS.md、[constitution.md](constitution.md)、[Architecture.md](Architecture.md)、[plan.md](plan.md)及本功能文档。保留用户修改。按阶段开发、执行可用检查，提交并推送当前开发分支，报告提交、实测结果和待验证项。等待用户 fetch、Review、本地验收及下一阶段授权。不创建 PR，不合入 main。

| 阶段 | 主要交付 | 通过条件 |
| --- | --- | --- |
| 一 | 新资源索引和共享解析 | 可离线找到材质及字符串表，UE 能按使用点正确解析 |
| 二 | 实例属性生成与回写 | 同一按钮的三个实例独立显示面额，保存重载并重新生成后保持差异 |
| 三 | 完整 Brush 与本地化文本 | 原生和复用组件共用规则，视觉与本地化身份可还原 |
| 四 | 自定义结构、容器与类引用 | 复杂配置稳定往返，错误输入在写入前拒绝 |

下文 C++ 路径相对 `Source/AutoBlueprintEditor/Private/`。模块名可按实际代码结构调整。

## 2. 第一阶段 · 资源索引与管理

第一阶段的资产采集位于 `AssetIndex/ResourceIndex`，共享类型判断位于 `Assets/ResourceType`。验收入口为 `AutoBlueprint.InstanceResources`。本阶段保留布局 Schema v1，实例赋值从第二阶段开始。

1. 先固定新旧索引样例及升级测试。扩展 `AssetIndex/AssetIndexStore`、`AssetIndexListener`、`AssetIndexActions`，分类型采集 Material、MaterialInstanceConstant 和 StringTable。复用现有范围设置、成功保存监听及重建确认，保留旧纹理和蓝图记录。
2. 给每张表生成一份可独立校验的明细文件。对比内容后按需写入，重建预览同时列出缺失或变化的明细。确认前复核配置、主索引和关联明细。验证错误恢复和多人协作保护。
3. 扩展 `Scripts/Tools/query_asset_index.py` 与 `Scripts/Tests/asset_index_test.py`。只有索引和明细也能按类型、目录、材质域、Key、源文本组合查询。稳定排序，区分无结果与读取失败。
4. 扩展 `Layout/LayoutSpec`、`LayoutValidation`、`Assets/ResolvedResources` 及任务报告。分离引用现有资产和仅限 PNG 的导入路径。收集每个别名的预期类型，加载前检查冲突，按对象路径复用。先用 C++ 测试直接覆盖资源解析，后续阶段接入对应布局消费点。不能让旧的仅贴图字段接受任意 UObject。

**验收**

- 从只有纹理与蓝图的旧索引升级。手工保存、重启、重建和清理后旧记录仍在。取消预览不产生主文件或明细。缺少本机资产时不删除他人记录。
- 同名表分目录，两个 Key 同文均可查。修改一张表的一条源文，其他明细及未变主文件字节不变。切换语言不写翻译。模拟只读、外部变更、路径越界、身份错配、文件缺失及中途失败，核对诊断与重试。
- UI、Surface 材质及实例均被收录。检查父材质、有效域及资源解析类型。普通材质属性允许兼容的非 UI 材质，Brush 拒绝。复跑 AssetIndex、P4、P6，确认共享文件和自动化临时文件隔离。

## 3. 第二阶段 · 实例属性核心

示例见 [instance_amounts.layout.json](../Examples/instance_amounts.layout.json)，项目示例父类为 `UInstanceAmountExample`。验证入口为 `AutoBlueprint.InstanceProperties`，具体步骤见[验收文档](WidgetInstanceProperties-Validation.md)。

1. 在 `Resources/Schemas/layout.schema.json` 和 C++ 对应校验器中为 P9 UserWidget 增加可选对象。覆盖旧布局、空对象、重复键、非法 null 及路径诊断。保留通用字段、类路径与 Named Slot 原行为。
2. 在 `Widgets/InstanceProperties/` 建立共享类型处理入口，统一发现、预检、解析、赋值、默认值比较及导出。将 `AssetIndex/WidgetIndex.cpp` 的 `CollectExposedProperties` 接入，增加 `assignable` 与枚举详情。旧能力记录缺失时提示重建。后续阶段新增类型同步更新能力。
3. 实现 bool、int32、十进制字符串 int64、float、double、FString、FName、两类枚举、FVector2D、FMargin、FColor、FLinearColor、贴图及材质引用。此时组件 FText、Brush 和复杂类型仍标不可赋值。通用递归处理接口先通过测试夹具验证。
4. 在 `Widgets/WidgetClassReference` 解析后根据真实属性预检。由 `WidgetTreeBuilder` 和 `WidgetBuildHandlers` 在组件模板构造后、编译前应用值。编译重实例化后重新取得必要对象，不跨编译缓存失效指针。沿用 `Assets/LayoutBlueprintBuilder` 保存顺序。
5. 接入 `Writeback/LayoutTemplate`、`LayoutFidelity`、`LayoutWriteback`、`LayoutExport` 和两个交互入口。引入完整成功、部分成功、失败结果与逐项诊断。复用现有弹窗及中英文显示规则。日志必须覆盖无交互调用。生成方向严格拒绝不支持的显式输入。

**验收**

- 设计一个默认 Amount 为 1 的测试按钮，三处分别省略、赋 5、赋 10。编译保存、卸载重载、实例化并检查真实值及显示。组件原资产、CDO、其他实例不变。回写只保留 5 和 10，改默认值后重新生成验证继承。
- 核对父类属性与子类默认值。覆盖 int64 两端及超过安全整数精度的值，整数越界、错误类型、显示名冒充枚举内部名、非法 Key、只读和未知属性。先放合法 PNG 再放错误属性，确保失败不产生纹理或蓝图。
- 贴图默认非空时清空生成 null，省略则继承。测试跨节点同图去重及类型冲突。修改支持的 Amount 和不支持的 ClickSounds，回写和独立导出都保留 Amount、逐项警告并只显示一次汇总。原值未改不报警。叠加不支持控件、只读文件或还原错误时整体失败，目标字节不变。
- 复跑 P9 两个页面、首次绑定、拒绝回写、未关联导出及跨包保护。检查 Lua 调用与编辑器结果一致。

## 4. 第三阶段 · 完整 Brush 与 FText

方案 A 修正范围为 Brush 颜色。取消显式色表，保留固定颜色、HDR 与三种动态规则。回归须覆盖资源导入前拒绝、旧布局保护、默认继承、组件差异、编译及冷启动。验收依据见 Validation 第 5 节补验。

1. 对照 UE 5.3.2 公共头文件、反射和 Designer 建立 Brush 可编辑字段清单。逐项列出默认值、序列化、还原方法和测试。盘点原生 Brush 使用点，旧版 Image/Box、按钮各状态及已有 Tint 和 Margin 案例作为兼容基线。
2. 在统一类型处理入口实现 Brush 全部可编辑字段及递归差异。接入 `WidgetBuildHandlers`、`Writeback/WidgetAppearance`、资源收集和还原比较。覆盖引用替换、清空、无资源以及 UI 材质。已有组件的尺寸与新建原生贴图 Brush 的默认行为分别处理。
3. 同步扩展原生 TextBlock 与组件 FText。实现普通字符串、显式 Namespace/Key/Source、String Table 别名及 Key。读取源身份并校验表条目，避免将当前语言显示文本固化。将 `U_` 约定记入 Agent 使用说明，插件不处理前缀。
4. 更新 Schema、索引能力、示例及双向验证。检验原生控件与组件混用同一资源时仍只产生一条声明。无法表达的旧原生样式继续执行原有保护。

**验收**

- 逐字段及组合核对 Brush，包括圆角、描边、颜色规则、镜像、平铺、边距。组件 200 × 80 换图 400 × 160 仍为 200 × 80，显式尺寸覆盖。原生贴图路径在正常渲染及 NullRHI 下都核对序列化尺寸。
- 普通空文本、已带 `U_` 的文本、本地化原文、同字不同 Key 和共享表引用均往返。切换中英文后核对显示和导出身份，测试缺 Key、错误表类型、未注册引用、混合字段。表资产本身不被修改。
- 固定视口、DPI、字体及贴图复查 P4、P7 和 P9。渲染和可视化使用正常 RHI。无渲染环境只验证数据。

## 5. 第四阶段 · 复杂属性与类引用

按 [v3 协议](AssetIndex-v3.md) 分五步实施。4.1 已实现，等待 UE 本地验收。4.2 及之后尚未开始。每步同步正反例、诊断及[验收第 4.1 节](WidgetInstanceProperties-Validation.md)。

| 步骤 | 工作内容 | 完成条件 |
| --- | --- | --- |
| 4.1 类型描述与索引 | C++ 和 Python 共用格式样例。实现 types、递归校验、旧版读取、升级预览、增量合并、清理和离线展开 | 两个组件共享类型且默认值独立。冲突、循环、超限及悬空引用有路径可查。未实现赋值的属性保持不可赋值 |
| 4.2 结构体 | C++ 及蓝图成员映射、递归预检、默认值合并、模板赋值与差异导出 | 单改嵌套字段不改变同级值，重载后可还原，歧义在写入前被拒绝 |
| 4.3 容器 | TArray、TSet、TMap 及合法嵌套，递归收集资源、整体替换、稳定输出 | 省略属性继承组件默认值，[] 清空整个容器，null 拒绝（资源引用仍用 null 清空），重复及非法输入有定位，结构体元素从类型默认值构建 |
| 4.4 类引用 | TSubclassOf 解析蓝图和原生类，校验基类、抽象限制及循环依赖 | 不创建实例，不实现 widget_ref，公开 Widget 引用仍不可赋值，内部绑定控件继续排除 |
| 4.5 综合回归 | 重建索引并查询，回归前三阶段、旧版兼容、退出保存、回写和独立导出 | 用新目标包重新生成并对照字段，核对跳过范围、恢复提示与文件保护 |

**验收**

- 测试包含结构体、资源和枚举的容器，改一个嵌套字段、清空容器、重复导出，核对默认继承、内容一致和稳定排序。验证错误键、错误元素、超限输入、缺失类、不兼容类及循环依赖不会产生新资产。
- 同一配置生成、重载、手改、回写、改用未占用的目标包重新生成，再核对组件值。测试支持字段与无法表达成员并存时的跳过范围、日志和恢复提示。

## 6. 共用检查与恢复

- 离线执行插件现有 Lua、Python 回归及本阶段新增测试。Windows Python 可用 `-X utf8`。逐阶段同步 Schema、类型能力、Agent 示例及诊断说明。
- 使用临时索引、配置副本和隔离资产目录。操作前后检查共享文件、目标资产和测试残留。真实 UE 编译、编辑器自动化、PIE 行为和视觉验证分别记录，离线结果不代替 UE 验收。
- 保留 CreateOnly、PIE/SIE 写入限制、单次 Build 边界和既有资源保护。索引异常时保留已保存资产，恢复有效文件及权限后重新预览。回写失败保留蓝图与原 JSON，部分成功需按日志手动恢复跳过项。
- 本计划不包含批量生成、Asset Sync、翻译管理、Agent Skill 实现、材质参数编辑或后续新控件开发。
