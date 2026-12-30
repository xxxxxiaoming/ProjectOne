# AutoBlueprint 开发完成检查

每次交付前逐项判断「涉及 / 不涉及」。涉及的条目按检查步骤回归，报告实测结果、跳过原因和待本地 QA 项。新条目须有 QA 证据，记录复现条件、确证范围及下一次的判定标准。以各阶段原始验收表为准，本文不代替验收。

## 1. 色表引用被写成固定色 · 932acda 专项复测通过

- **证据**　实例属性第三阶段，`62bd5f8` 在 UE 5.3.2 Win64 编译通过。D3D12 的 `NativeAppearance` 多次在 `WidgetStyle.Disabled.TintColor.SpecifiedColor.R` 失败。三次隔离诊断均为导出前引用 Panel，JSON 仅有 RGBA，重建后变成固定色。
- **确证原因**　5.3.2 的 `SlateColor.h` 第 89–93、136–154、178–182 行显示，公开相等比较包含原始 SpecifiedColor。表项引用的该字段没有颜色语义，可能与新建候选不同。旧逻辑匹配失败后，IsColorSpecified 仍为真，GetSpecifiedColor 返回解析色，导致引用丢失。
- **修复**　`932acda` 修复内存中错误降级为固定色的问题，原 NativeAppearance 和 BrushColorIdentity 专项复测通过。后续方案 A 取消表名读写，仍保留规则和默认值比较。
- **检查**　同显示值的固定色与色表不能合并。显式引用应拒绝，原 JSON 字节不变。按钮边距和画刷尺寸变化仍须阻止错误还原。

## 2. 首轮色表修复编译失败 · 932acda 专项复测通过

- **证据**　第三阶段首轮未提交补丁在 Win64 Development Editor 编译时报 `BrushValue.cpp(221) C2248`，退出码 6，自动化未运行。QA 本地日志为 `Saved/IP3-RoundedBox-20261228/Final/Build.log`。
- **确证原因与修复**　安装版 `SlateColor.h` 第 234–243 行中，SpecifiedColor 和 ColorUseRule 为 protected，ColorTableId 为 private，且无反射字段或公开 getter。已移除派生类直接读取私有成员的代码。
- **检查**　先在目标引擎核对访问级别和反射标记，编译 ProjectOneEditor Win64 Development，退出码为 0 后再运行第 1 项。离线语法分析不能验证 UE 成员可见性。

## 3. P4 贴图宽度偶发异常 · 偶发待观察

- **证据**　[实例属性验收第 5 节](WidgetInstanceProperties-Validation.md#5-检查记录与本地验收)第一、二阶段均记录 D3D12 首轮 `Brush.ImageSize.X` 失败。第二阶段 `P4.SaveReloadAndLua` 首轮使 P4 为 4/5，重启后 5/5。**根因未确定**。历史 `cea6bc4` 处理的是 NullRHI 缺平台数据时回退导入尺寸。
- **检查**　普通渲染先跑 P4，再单独跑 NullRHI 数据检查。失败先保留首轮日志，记录 ① RHI、纹理路径与平台数据是否可用，② 导入尺寸、实际尺寸和预期尺寸，③ 加载、纹理编译与重载时序。对照资源解析、模板赋值、保存重载三个时点的尺寸。再重启复跑单项和整组，保持原 8 × 8 断言。

## 4. 材质 RoundedBox 缺圆角 · 引擎原生限制

- **证据**　第三阶段 QA 对照中，纯色和贴图的圆角、描边通过。UI 材质与手工同配置的原生控件呈现一致，材质路径缺少圆角。依据 UE 5.3.2 `SlateRHIRenderingPolicy.cpp` 第 1574–1577 行的渲染分支。
- **检查**　固定 RHI、尺寸、DPI、半径和描边，分别对照纯色、贴图、UI 材质的原生与生成控件。先核对序列化字段，再核对画面。仅生成控件与原生对照不同才继续排查插件。

## 5. 公开 Widget 引用从索引消失 · 已修复且验收

- **证据**　实例属性第二阶段 `1440154` 的 Preflight 和保存后磁盘索引都缺 TargetWidget。见[进度第 4 节](DevelopmentStatus.md#4-第二阶段复验与后续观察)及 `20ff522` 复验。
- **确证原因与修复**　UVisual 的 DefaultToInstanced 使公开引用也可能带 CPF_InstancedReference。`885e2fc` 调整收录判断，保留内部控件过滤和不可赋值限制。
- **检查**　跑 Preflight，再保存 WBP_DenomButton，不加 `--assignable` 查询 TargetWidget。预期字段存在且为 false，AmountLabel 不收录。显式 null 和资源引用均须在创建包或导入前报 UNASSIGNABLE_INSTANCE_PROPERTY。

## 6. Unity Build 名称冲突 · 已修复且验收

- **证据**　[P2 本地编译记录](P2-Validation.md)首次编译出现 C2668 和 C4456。匿名命名空间的 Error 重载在合并编译时有歧义，局部 Keys 遮蔽外层变量。
- **修复与检查**　`f19a2ad` 为辅助函数和局部变量分别命名，后续验收见 `ef66800`。保持 Unity Build 开启，新增文件检查同编译单元重名和遮蔽，编译及 P2 自动化均应通过。

## 7. 控制台引号参数被拆开 · 已修复且验收

- **证据**　[P1 第 7 节](P1-Validation.md)首轮输入 `"hello world" "中文参数"`，UE 先按空白拆分，原工具把碎片直接传给 Lua。
- **修复与检查**　`01f6038` 在 RunScript 中合并引号参数。运行 `AutoBlueprint.P1.ConsoleArguments`，核对中文、空参数、转义、非法引号拒绝及错误后恢复。连续空白按约定规范化为一个空格。

## 8. Windows 符号链接权限 · 环境/测试限制

- **证据**　[实例属性验收第 5 节](WidgetInstanceProperties-Validation.md#5-检查记录与本地验收)第二阶段 Windows 索引脚本 13 项中 12 项通过，符号链接用例因权限跳过，目录联接补验越界拒绝通过。
- **检查**　在隔离目录运行 `asset_index_test.py`，分别记录原用例与补验。两种路径均应拒绝越界。环境跳过保留原状态，不能计为产品缺陷或原用例通过。

## 9. 编译复制与冷启动丢失色表项 · 引擎原生限制

- **证据**　HappyMY7 独立工程 `PanelProbe_53_1229` 未加载插件。SaveProbe.log 中 Panel/Panel 复制后及编译生成树变为 SelectParent/User16，ColdProbe.log 中变为 AccentPurple/User16。固定红色保留。
- **原因**　UE 5.3.2 的 ColorTableId 不参与常规属性序列化。把 Panel 读入预设 Black、Select 的目标，分别仍为 Black、Select。具体错误枚举值不可预测。
- **检查**　引擎缺陷尚在。方案 A 从输入及写出端拒绝显式色表，复核普通 Button 和仅修改 Normal 的往返，检查旧源文件和独立导出保护。升级引擎时单独复测复制、模板、生成树和冷启动。

## 10. 保存资产后退出时 FAssetIndexListener::Flush 崩溃 · 已修复并验收通过

- **修复**　方案 B（`25d9be4`）在 OnEnginePreExit 处理尚未写入索引的保存记录，跳过预览生成。模块卸载时 Stop 只清理监听，不再调用 Flush。旧路径可能在 StaticExit 后读取设置类默认对象，具体访问冲突行尚未由原始调用栈确认。
- **复验**　[2026-12-30 本地记录](AssetIndex-Validation.md#保存资产后退出--专项复验)（`ebbeaff`）确认原流程连续 20 次正常退出，每次退出前都有 1 条记录等待写入，未出现访问冲突或跳过写入警告。同一帧保存 6 次后写入 4 条记录，冷启动读回正确。空队列和无效目录配置下均正常退出，原索引不变。
- **回归**　按 [AssetIndex 验证第 4.3 节](AssetIndex-Validation.md) 检查退出码、待写入数量及冷启动后的索引内容。若所有记录都已在退出前写完，需再测保存后立即退出。
- v2 保存卸载进程写完报告后访问冲突，退出 3，见 `IP3-BrushColorIdentity-v2-20261228/Panel-SaveReload.log`。与色表问题的关系未确认。保留进程退出码和调用栈，报告生成不能代替正常退出。
