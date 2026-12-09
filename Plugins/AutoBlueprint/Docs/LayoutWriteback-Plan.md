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

在 UE 5.3.2 编译 ProjectOneEditor 后，可先在 Output Log 运行 `Automation RunTests AutoBlueprint.LayoutWriteback`。该用例创建独立的临时 JSON，检查布局字段写回、结构不匹配时保留源文件，以及未保存的编辑不能写回。

从 `UIBlueprintLayouts/` 下的文件新生成的蓝图会自动关联。已有 P7 蓝图先在 Output Log 执行以下命令，在文件选择框选中 `UIBlueprintLayouts/p7_cashier.layout.json`。若本地使用另一个包名，命令参数和 JSON 的 `asset.package_path` 应对应实际蓝图。保存蓝图以持久化关联。

```text
AutoBlueprint.BindLayout /Game/UI/AutoBlueprintTests/P7Cashier/WBP_P7_CashierMain
```

弹窗显示源文件路径。「是」覆盖 JSON，「否」仅保存蓝图。

1. 手调 `TXT_Paid` 字号和 `BTN_Confirm` 位置并保存。选择「仅保存蓝图」，检查蓝图已保存且 JSON 字节一致。
2. 再做一次手调并保存，选择「覆盖 JSON」，检查两个字段采用蓝图当前值，原有资源声明保持一致。
3. 从覆盖后的布局用新目标包名重新生成，核对字号和按钮位置。重启编辑器后再调整一次，确认原关联仍有效。
4. 分别试一次空保存、自动保存、正常 GenerateFromFile，检查不会弹窗。将源文件临时设为只读，再调整蓝图并选择覆盖，检查错误提示、JSON 原文和已保存的蓝图。恢复文件可写后，在 Designer 临时改一个控件名称，再次覆盖应提示结构不匹配。

## 4. 检查记录与本地验收

| 检查 | 状态 |
| --- | --- |
| 首版简化方案 | 已确认 |
| 离线回归 | 9 个 Lua 测试脚本和 4 个 Python 检查脚本通过 |
| UE 自动化：临时布局回写与拒绝场景 | 已添加，待本地执行 |
| UE 5.3.2 保存提示与文件写入 | 待本地验收 |
| P7 往返及失败场景 | 待本地验收 |
