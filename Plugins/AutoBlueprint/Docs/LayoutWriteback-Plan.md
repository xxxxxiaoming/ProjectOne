# AutoBlueprint 布局回写计划

首版方案已确认。分支为 `feature_auto_blueprint_layout_writeback`。交互和字段范围见 [实现方案](LayoutWriteback-Design.md)。

## 1. 打通来源关联与保存提示

- 确认 UE 5.3.2 的包保存通知能区分用户主动保存、插件生成和自动保存。验证主动保存成功后再弹窗。
- 在文件生成入口保存源 JSON 相对路径和所有者。为旧 P7 蓝图提供一次手动关联，并验证重启后还能读取绑定。
- 接入「覆盖 JSON」和「仅保存蓝图」，覆盖操作复用本次成功保存的模板数据。

## 2. 实现 JSON 覆盖

- 从蓝图模板读取方案中列出的字段，按原有 JSON 节点覆盖。校验固定或拉伸锚点、Padding、对齐、字号和 SizeBox 取消覆盖。
- 复用文档结构与字段校验，保持现有生成预检。替换文件前复核绑定与路径，验证写入失败时原文件保持完整。

## 3. 用 P7 验收

编译配置、P7 操作步骤和预期结果见[布局回写验证](LayoutWriteback-Validation.md)。本地结果统一记录在[第 5 节「检查记录与本地验收」](LayoutWriteback-Validation.md#5-检查记录与本地验收)。
