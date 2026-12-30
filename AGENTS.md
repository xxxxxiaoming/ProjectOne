# ProjectOne 开发入口

本项目使用 Unreal Engine 5.3.2 和 UnLua 2.3.6。

## 开始工作前

- 检查当前分支和工作区状态，保护用户已有的提交及未提交修改。
- 开始模块开发、修复、审查、排查、测试、文档或交接任务前，主动阅读对应模块的 AGENTS.md，并遵循其中的工作流程。无需等待用户提醒。

## AutoBlueprint

涉及以下任一内容时，先阅读 [Plugins/AutoBlueprint/AGENTS.md](Plugins/AutoBlueprint/AGENTS.md)，即使本次工作只涉及插件目录之外的文件。

- AutoBlueprint 插件的开发、维护、测试、验收、文档及交接。
- Widget Blueprint 自动生成、组件复用及实例属性。
- 布局 JSON 的生成、验证、导出及回写。
- Asset Index 资源索引。
- 与 AutoBlueprint 相关的项目级 C++、Lua、测试资源及布局文件。

按插件入口规定的顺序阅读交接规范、开发进度、项目规范、架构、总体计划及当前功能文档。独立 QA 验收按该入口的专门指引执行。

## 交付与阶段确认

- 完成获授权的阶段后，按模块流程交付，等待用户 Review 和本地验证。验收通过后仍需用户明确授权才能进入下一阶段。
- 未经用户明确授权，不得合并 main、创建 PR 或强制推送。
