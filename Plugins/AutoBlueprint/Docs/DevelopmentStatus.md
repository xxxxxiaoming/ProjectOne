# AutoBlueprint 开发进度

**Widget Instance Properties 前三阶段均已验收通过。** 用户已确认第三阶段按方案 A 验收。保存资产后退出时的索引崩溃已复验通过并关闭。4.1 类型描述和索引已实现，等待 Review 和 UE 本地验收。4.2 尚未授权。

4.1 Review 已调整类型识别和赋值检查，补充默认值校验、未保存结构体保护、清理确认后的复查及反射测试。基于 2f329df，待本地验证 Save All、清理期间恢复资产、立即退出及历史功能。尚未进入 4.2。

4.1 补充修复基于 89f1000。越界 Brush 不再进入待写索引，磁盘读取仍严格校验。新增 BrushDefaults、ReviewCases 磁盘保护及 P4 资源别名断言，待 UE 5.3.2 本地编译和验证。

## 1. 分支与版本

- 仓库 `xxxxxiaoming/ProjectOne`。集成分支 `feature_auto_blueprint_plugin`，当前功能开发分支 `feature_auto_blueprint_widget_instance_properties`。不要把工作区目录名当成分支名。
- 功能分支基线 `33e0462`，已包含 Layout Writeback 和 Asset Index。首次接手按 [交接规范](Handover.md) 第 3 节重新检查远程 HEAD。下面的提交是追踪依据。
- 当前功能的[设计](WidgetInstanceProperties-Design.md)、[四阶段计划](WidgetInstanceProperties-Plan.md)和[验收记录](WidgetInstanceProperties-Validation.md)配套阅读。用户维护第 5 节，各阶段分开判断。

| 关键提交 | 内容 |
| --- | --- |
| `cc50833` | 确认实例属性设计及四阶段计划 |
| `611e1d9` / `9c77049` | 第一阶段交付及本地验收 |
| `8021c83` / `60c21ed` | 第二阶段实现及 CanBeExposed、ProcessProperty 等重命名 |
| `1440154` | 第二阶段本地验收记录，4 项通过、2 项未通过 |
| [885e2fc](https://github.com/xxxxxiaoming/ProjectOne/commit/885e2fc1cf2205cff670a7d3a6975edc1a645552) | 公开 Widget 引用过滤修复及回归测试 |
| [20ff522](https://github.com/xxxxxiaoming/ProjectOne/commit/20ff522a49a99bbe5d9df246524ab159c13db629) | 第二阶段复验通过，原两项失败已关闭 |
| `41c2757` / `145bf49` / `b327869` | 第三阶段方案 A 实现、校验职责说明及本地复验 |
| `25d9be4` / `ebbeaff` | 资产索引退出修复及复验。Win64 编译通过，自动化 12/12，保存、卸载、重载后退出 20/20 |

## 2. 已完成的开发

| 范围 | 已验收能力 | 依据 |
| --- | --- | --- |
| P0–P3 | 无需 Play 的生成链路、编辑器 Lua 宿主、Schema 校验与蓝图持久化 | [总体计划](plan.md)及各 P 阶段验收文档 |
| P4–P7 | 资源与样式、容器和 Slot、环境隔离与资产保护、收银台试用 | [P4](P4-Validation.md)、[P5](P5-Validation.md)、[P6](P6-Validation.md)、[P7](P7-Validation.md) |
| P8–P10 | 布局与滚动、UserWidget 复用与 Named Slot、动态列表及条目容器 | [P8](P8-Validation.md)、[P9](P9-Validation.md)、[P10](P10-Validation.md) |
| Layout Writeback | 已关联蓝图整树回写，未关联蓝图导出新布局 | [两阶段验收](LayoutWriteback-Validation.md) |
| Asset Index | 贴图及 Widget Blueprint 索引、可复用标记、描述、标签和预览 | [两阶段验收](AssetIndex-Validation.md) |

## 3. 当前 Feature

| 阶段 | 状态与边界 |
| --- | --- |
| 一 · 资源索引与管理 | 5 项通过。v2 索引兼容读取 v1，收录材质、材质实例和字符串表，支持离线查询与按类型解析 |
| 二 · 实例属性核心 | 6 项通过。生成预检、实例赋值、保存重载、索引、回写与独立导出已验收 |
| 三 · 完整 Brush 与 FText | 已验收。方案 A 拒绝显式 Slate 色表引用。覆盖原生及组件 Brush、UI 材质、文本身份和字符串表。无对应本地化文本时由 Agent 按设计使用 U_ 前缀 |
| 四 · 复杂属性与类引用 | 4.1 [v3 公共类型索引](AssetIndex-v3.md)待验收。结构体、容器和 TSubclassOf 只提供描述，没有开放布局赋值 |

组件示例见 [三按钮布局](../Examples/instance_amounts.layout.json)。父类位于 [项目测试目录](../../../Source/ProjectOne/AutoBlueprintTests/InstanceAmountExample.h)。默认面额 1，两个覆盖值 5、10。省略继承组件默认值，支持的对象引用允许 null 清空。int64 用十进制字符串，枚举用内部名。

## 4. 第二阶段复验与后续观察

原失败发生在两处。Preflight 直接检查内存中的组件描述，手工保存后查询磁盘索引，两者都缺少 TargetWidget。共同路径是 DescribeWidget → CollectExposedProperties → CanBeExposed。单独清缓存或修改 Python 查询无法解决内存断言。

[PropertyTypes.cpp](../Source/AutoBlueprintEditor/Private/Widgets/InstanceProperties/PropertyTypes.cpp) 原先统一排除 CPF_InstancedReference。UWidget 继承 UVisual 的 DefaultToInstanced，公开引用也可能携带此标志。修复仅允许指向 UWidget 或其子类的 FObjectProperty 通过该项检查，保留只读、BindWidget、内部控件等过滤。KindOf 仍将 Widget 引用判为不支持。

[WidgetInstanceTests.cpp](../Source/AutoBlueprintEditor/Private/Tests/WidgetInstanceTests.cpp) 保留原断言，并新增内部 AmountLabel 确实生成但不收录、显式清空 TargetWidget 被拒绝的检查。用户在 UE 5.3.2 下编译通过，InstanceProperties 首轮和重启复跑均为 2/2。实际索引包含 TargetWidget 且 assignable=false，内部 AmountLabel 未收录。显式传入 null 或资源引用均在写入前被拒绝。

另记 P4 首轮 Brush.ImageSize.X 失败，重启后整组 5/5 通过。此次为 D3D12，不能直接套用历史 NullRHI 原因。若复现，先记录纹理、平台数据、实际尺寸和加载时序。

## 5. 接手后先做什么

1. 核对远程 HEAD 和最新验收记录，确认有无后续变更。
2. 第三阶段见 [方案 A 本地验收结论](WidgetInstanceProperties-Validation.md)。其中记录的退出失败已在后续[资产索引专项复验](AssetIndex-Validation.md)中通过，原始记录保留。UE 5.3.2 的色表限制仍然存在，见 [BugWall 第 9 项](BugWall.md)。
3. 按[验收第 4.1 节](WidgetInstanceProperties-Validation.md)先验 4.1。云端 Lua 8 个脚本及 Python 7 个脚本通过，其中资产索引 18 项通过。未执行 Win64 编译、编辑器自动化或真实保存退出。收到本地结果及明确授权后才进入 4.2。

第三阶段云端检查基于 `86d8d30` 开发。Linux 下用仓库内 Lua 5.4.4 源码编译的临时解释器运行 8 个 Lua 脚本，Python 3 运行 7 个脚本，全部退出 0。资源索引 13/13，无跳过。新增[样例](../Examples/instance_appearance.layout.json)与 Schema 正反例通过。云端没有 UE 5.3.2 公共头文件和 Windows 编辑器，未执行本地编译、反射与 Designer 比对、自动化、保存重载、PIE 或 RHI 验证。P4 原断言未改，偶发问题仍待观察。

### 仅在相关回归或问题复现时使用

普通渲染模式逐组运行以下命令，再按[验收文档](WidgetInstanceProperties-Validation.md)第二阶段编译及三个按钮示例复查。

```text
Automation RunTests AutoBlueprint.InstanceProperties
Automation RunTests AutoBlueprint.AssetIndex
Automation RunTests AutoBlueprint.LayoutWriteback
```

确保 WBP_DenomButton 已标为可复用且在收录范围。重新保存组件或经预览确认重建，随后从项目根目录查询。不要用 `--assignable` 过滤 TargetWidget，它预期不可赋值。

```powershell
python -X utf8 Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --reusable --name WBP_DenomButton --property TargetWidget
```

核对结果中组件路径正确，TargetWidget 存在且 assignable 为 false，Amount 为 true，ClickSounds 为 false，AmountLabel 和 ReadOnlyAmount 缺席。布局显式传入 TargetWidget 即使为 null 也应在写入前报 UNASSIGNABLE_INSTANCE_PROPERTY。若仍缺字段，观察实际反射标志和 CanBeExposed 返回分支，保留错误路径与日志。

## 6. 后续独立事项

[Asset Sync](AssetIndex-Plan.md) 后续处理源图变化、引用影响预览和用户确认后的重新导入。批量调度 GenerateBatch 及其他原生控件按[总体计划](plan.md)另行安排。上述事项均未获本轮实施授权。

切换分支、取得新验收结论或完成交付时更新本文。长期工作流程见 [Handover.md](Handover.md)，入口见 [AGENTS.md](../AGENTS.md)。
