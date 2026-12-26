# AutoBlueprint 开发交接规范

新会话先读 [AGENTS.md](../AGENTS.md) 和 [开发进度](DevelopmentStatus.md)。本文件记录长期协作方式。当前分支、未解决问题和下一步以最新远程记录及用户指示为准。

## 1. 项目与环境

仓库为 `xxxxxiaoming/ProjectOne`，插件位于 `Plugins/AutoBlueprint/`。目标为 UE 5.3.2、Win64 Development Editor、UnLua 2.3.6。工具在编辑器中从布局生成、编译和保存 Widget Blueprint，无需进入 Play。另用 Designer、PIE 或独立窗口验证真实显示与行为。

## 2. 从哪里看代码

以下 C++ 路径相对 [AutoBlueprintEditor/Private](../Source/AutoBlueprintEditor/Private/)。

| 要查的问题 | 入口与职责 |
| --- | --- |
| 命令与 Lua | [Scripts/Lua](../Scripts/Lua/) 编排流程。AutoBlueprintLibrary 和 AutoBlueprintSubsystem 提供受控编辑器接口 |
| 布局是否合法 | [Schema](../Resources/Schemas/layout.schema.json) 定义结构。Layout/ 负责结构、默认值、语义和路径诊断，Widgets/WidgetClassReference 解析组件类 |
| 资源和控件如何生成 | Assets/ResolvedResources 解析依赖，Widgets/WidgetTreeBuilder 创建模板，Assets/LayoutBlueprintBuilder 协调编译和保存 |
| 组件可配置哪些属性 | AssetIndex/WidgetIndex 采集属性。Widgets/InstanceProperties/ 统一判断能力、校验、赋值及导出 |
| 编辑后如何还原 | Writeback/ 负责关联回写和独立导出，LayoutFidelity 在临时树上核对还原结果 |
| 如何复现 | [Examples](../Examples/)、[离线测试](../Scripts/Tests/)、[UE 自动化](../Source/AutoBlueprintEditor/Private/Tests/) 和相应 Validation 文档 |

## 3. 开发前检查

先检查仓库根目录至目标文件沿途适用的 AGENTS.md。按插件入口给出的顺序读文档。历史方案须结合当前功能文档、实现和测试理解。不要依赖旧对话可访问。

在仓库根目录执行以下只读检查。将占位符换成用户指定或进度文档中记录的分支，先确认两者一致。

```bash
git status --short --branch
git remote -v
git ls-remote origin refs/heads/<目标分支>
git fetch origin <目标分支>
git log -1 --oneline FETCH_HEAD
git log --oneline --left-right HEAD...FETCH_HEAD
git diff --stat HEAD FETCH_HEAD
```

fetch 更新本地 Git 引用，不切换工作区。仅审查时可用 `git show FETCH_HEAD:相对仓库根目录的文件路径`。实施前确认同一分支、改动安全且可快进，再执行 `git merge --ff-only FETCH_HEAD`。若有分叉，先查清双方提交。不要用 reset、clean、覆盖或强推消除差异。无法访问远程时明确说明版本限制。

## 4. 需求与决策

先用具体 UI 场景讲清目标，核对已有能力、兼容性和失败行为。使用 Grill Me 时先只读调查，每轮一个关键问题，给出推荐理由和取舍。已确认的结论不重复追问。新功能按约定编写 Design、Plan，明确范围、阶段、样例和验收标准。用户要求先在对话中 Review 时先交草稿。方案确认与开始编码分别判断。

## 5. 分阶段实施

收到明确授权后只实现当前范围。先确定成功与拒绝用例，再改共享规则和调用点，最后同步测试、Schema、样例及文档。公开协议变化要交代旧输入、默认值、迁移及失败诊断。每个阶段提供可重复的验证步骤和清理方法。不要顺带启动后续阶段或无关重构。

## 6. Git 交付

插件集成分支是 `feature_auto_blueprint_plugin`。独立功能使用其 Plan 和用户指定的开发分支。新建分支、跨分支合并和 PR 按用户授权执行，默认不合入 main。切勿将集成分支的默认约定套到独立功能上。

正常交付时逐文件暂存，检查暂存差异和空白，排除临时工具、构建产物、无关资产及本机配置。遵循 Git LFS 和原文件换行格式。提交前复核远程是否有新提交，推送后比较本地提交与远程 HEAD。报告分支、提交链接、功能变化、实测结果、限制和本地验收入口，然后等待用户。用户明确暂不提交或暂不推送时优先遵从。

## 7. 编码习惯

遵循 [constitution.md](constitution.md)。C++ 控制块展开换行，独立语句各占一行。变量声明与操作、不同逻辑块用空行分开。函数名说明实际职责和副作用。例如 CanBeExposed 判断收录资格，ProcessProperty 在预检时只校验，在构建时才对模板赋值。按需补充英文注释，说明原因与边界。编辑器菜单、Tooltip、弹窗和用户可见诊断支持中英文，保留原始路径、字段名和错误码。

## 8. 验证与验收

先检查环境能力。离线测试从仓库根目录运行，Lua 5.4 和安装 jsonschema 的 Python 3 可用时，执行以下 PowerShell 命令。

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

缺少 UE 时明确标注未运行的项目。用户 fetch 后 Review，编译 ProjectOneEditor，在 Output Log 按 Validation 逐组执行自动化，再核对保存、卸载重载、实例化、Designer 和 PIE。视觉验收记录分辨率、DPI、字体及渲染模式。使用隔离副本，核对共享索引、配置和源文件前后差异。只清理本轮产生的测试数据。

用户通常只更新 Validation 的第 5 节并推送。以对应阶段的实际验收表为准，早期文档按指定章节，例如 P1 第 7 节。表格优先于开头、历史小结和进度摘要。保留原记录，由 Agent 同步其他摘要。分别说明通过、跳过、补验、未通过和未运行。

## 9. 验收失败后

先读取远程最新差异和失败记录，给出复现条件、调用链、实际值与预期值、对正式功能的影响。区分代码证据、推断与运行时实测。用户仅要求排查时先给方案，等获准再修。修复已有提交时先审查差异，避免重复实现。禁止降低断言、擅改验收结论。修复后重跑失败项和相关回归，仍由用户确认本地结果。

## 10. 已确定的设计边界

- 编辑器使用独立 FLuaEnv 和受控脚本。布局只承载数据。运行时资产不得依赖编辑器模块。
- 一次 Build 对应一个 UI 和一个目标蓝图包。导入资源单独报告。CreateOnly 保护已有目标，先预检再创建。区分构建、编译、保存及部分写入。GenerateBatch 仍为预留入口。
- 保留原生 Widget Blueprint。关联蓝图手动保存后可确认整树回写，拒绝时保留 JSON。未关联蓝图导出新文件，不自动关联。保护源绑定、并发修改和目标路径。
- Git 管理共享索引与目录配置。增量写入按最新范围过滤，重建先预览确认，清理单独选择。本地缺失不能据此自动删除团队记录。源图变化不自动 Reimport。
- exposed_properties 描述组件能力，instance_properties 只写本实例覆盖值。Agent 自动选择已标记可复用的组件，只填明确可赋值的属性。生成时以真实类预检，不能依靠索引绕过检查。
- 显式输入非法时拒绝生成。回写和导出仅可跳过与默认值不同、当前不支持的公开实例属性，逐项记录 INSTANCE_PROPERTY_SKIPPED，发布后一次汇总。无法还原的控件、Slot 或支持字段仍阻止写入。已保存蓝图不回滚。

## 11. UE 排查经验

| 现象 | 先检查 |
| --- | --- |
| Unity Build 重载歧义或 C4456 | 同一编译单元内匿名命名空间辅助函数重名、局部变量遮蔽 |
| TestEqual 报 C2666 | 实际值和预期值的类型、枚举包装和数值精度 |
| 修改纹理后异常 | PreEditChange 处理旧状态，PostEditChange 可能触发新编译。需要结果时等待对应任务 |
| Brush 尺寸为零或预览缺失 | 记录渲染模式。NullRHI 可能没有平台数据，正常渲染下的偶发失败要独立调查 |
| 字号回写失败 | UE 字号可能含小数，检查原始精度及 Schema |
| 编译后指针异常 | 蓝图可能重实例化，重新获取类、模板和反射字段 |
| 公开 Widget 引用消失 | UVisual 的 DefaultToInstanced 可使引用携带 CPF_InstancedReference。分开检查收录资格、内部控件身份和赋值能力 |

## 12. 沟通偏好

用中文。先给结论，再用具体控件、最小代码和实际值解释。用户追问时先回答原因，核对证据后再决定是否调整方案。明确哪些是建议、已确认决策、已实现行为或待验证项。不要把提问当成修改授权。

## 13. 文档维护

长期规则变化时更新本文件和入口，涉及项目规范时同步规范及修订记录。进度、分支、阶段交付、用户验收、缺陷和授权变化更新 [DevelopmentStatus.md](DevelopmentStatus.md)。只读任务中仅报告差异，等允许写入后同步。记录关键提交即可，实时 HEAD 每次重新查。避免让多份文档各自维护不同的验收结论。

## 14. 新会话启动指令

> 请接手 xxxxxiaoming/ProjectOne 的 AutoBlueprint。先读取 Plugins/AutoBlueprint/AGENTS.md，按入口核对远程分支、交接规范、开发进度和对应验收记录。如果当前分支没有交接文档，请从 feature_auto_blueprint_widget_instance_properties 读取。先用中文汇报实际 HEAD、已通过和待复验内容、后续建议及需要我决定的事项。只读接手，等我明确授权后再修改、提交或合并。
