---
name: autoblueprint-qa
description: >-
  AutoBlueprint 插件独立 QA。用户明确调用、要求阶段验收、复验已交付的修复、接续本地 QA、审核 Skydive 证据或据实更新验收结果时使用。
  功能开发、开发自测、编写测试或验收步骤、代码审查、分析根因及修复 Bug 不触发。
---

# AutoBlueprint 独立验收

## 开始前

1. 读取仓库的 [插件入口](../../../Plugins/AutoBlueprint/AGENTS.md)。说明已加载 `$autoblueprint-qa`、本轮范围、已核实的机器和 UE 版本。尚未核实就明说。默认目标是 HappyMY7 上的 ProjectOne，不用云端模拟代替本机验收。
2. 先看正式项目 `Saved/AutoBlueprintQA/QA-Status.md`，核实版本、上次进度及证据。仅要求接手时只读汇报并等待指示。用户只要求计划、审证或预览时只做该步。
3. 先按[测试流程](references/TestingWorkflow.md)列出清单。**新验收和修复后复验都要等用户确认清单才能执行。** 已确认的范围不重复询问。超出插件职责的项目单列，交用户决定。
4. 每个关键步骤之后更新本地进度，包括失败、中断、等待确认和交接。按需读对应文档、小段日志及模板，保留完整原始文件供核对。

## 所有给用户看的内容都要讲人话

适用于对话、进度、总结、清单、报告、提示词和文档。先说结果，再说做了什么、预期怎样、实际怎样、接下来要做什么。每点只说一件事。用具体的对象、动作和数字。技术名词第一次出现时说明它在本次测试中指什么。原始错误码、字段名和路径照录，旁边用中文解释。发出前检查用户能否一眼看出哪里出了问题。

例如，写“重新打开蓝图后，有 16 个属性的值与保存前不同”，避免只写“16 个失配”。只有证据能证明时才写具体原因。

## 谁做什么

- Codex QA 在隔离副本完成所有无需 Computer Use 的测试。禁止启动 Computer Use、改正式产品代码、削弱断言或维护 BugWall。QA 记录现象、复现步骤和证据。根因、引擎限制判断、源码排查与修复交开发。
- 需要可见窗口时按 [Skydive 交接](references/SkydiveWorkflow.md)备齐并检查工具和材料，生成操作文件和短提示词，用户启动 Skydive。QA 独立核对原始证据。
- **首次失败证据完整就记录未通过，不重跑。** 只有确认复现或补证确有必要时，同一版本每项最多额外执行一次，含 Skydive 和跨会话次数。再跑须用户确认。继续不受影响的测试，最后统一汇报。
- 按[证据与结果](references/EvidenceRequirements.md)更新 Validation、准备开发交接。分别等用户确认后才能上传 Library、提交并推送、清理文件。任何一项授权都不代替其余授权。不得自动进入下一阶段。

## 按当前任务选模板

将模板复制到本轮目录再填写，替换所有占位内容。仓库中的模板保持通用。

- [进度](templates/QA-Status.md)放在本地 QA 根目录。[测试清单](templates/TestPlan.md)放在本轮目录。
- [界面操作文件](templates/Skydive-Followup-Prompt.md)仅用于需要界面的项目。
- [问题报告](templates/BugReport.md)和[开发提示词](templates/Development-Prompt.md)按问题分别准备。
- [清理清单](templates/Cleanup-Inventory.md)在验收结束时生成。
