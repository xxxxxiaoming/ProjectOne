# AutoBlueprint 布局回写验证

适用 UE 5.3.2 Win64 Editor。验收目标是确认手动保存蓝图后，用户可以选择是否把 Designer 中的布局调整写回对应的 JSON。支持的字段见[布局回写方案](LayoutWriteback-Design.md)。

## 1 编译与自动化测试

编译 `ProjectOneEditor`（Development Editor / Win64），启动编辑器，在 Output Log 执行：

```text
Automation RunTests AutoBlueprint.LayoutWriteback
```

预期 `AutoBlueprint.LayoutWriteback.RoundTrip` 显示 Success。它使用临时 JSON，检查来源绑定、字号、SizeBox 取消宽度覆盖和显式高度 0，以及 Canvas 拉伸锚点的负边距。它还检查未保存的编辑、固定锚点的负宽度和控件改名会被拒绝。真实保存弹窗按第 3 节手动检查。

## 2 关联已有 P7 蓝图

打开已有的 P7 收银界面蓝图。在 Output Log 执行以下命令，选择项目中的 `UIBlueprintLayouts/p7_cashier.layout.json`，然后保存蓝图。这次如弹窗，先选「否」。

```text
AutoBlueprint.BindLayout /Game/UI/AutoBlueprintTests/P7Cashier/WBP_P7_CashierMain
```

命令参数和 JSON 中的 `asset.package_path` 都应是实际蓝图的包名。若本地验证用的是 `_V2`，请使用对应的包名和布局文件。从 `UIBlueprintLayouts/` 下的文件新生成的蓝图会自动关联，可直接从第 3 节开始。

## 3 在 Designer 验证两种保存选择

| 操作 | 预期结果 |
| --- | --- |
| 记下 JSON 中 `TXT_Paid` 的原字号。在 Designer 改为另一个值并保存，在弹窗核对路径，选「否」。 | 重新打开蓝图能看到新字号。和本次保存前相比，JSON 文件字节一致。 |
| 再将 Designer 字号改为 43（若当前已是 43，先改为其他值），将 `BTN_Confirm` 的 Canvas Slot 的 Position X 增加 10。保存并选「是」。 | `TXT_Paid.properties.font_size` 保存 UE 原生字号。项目使用默认 72 DPI 时，Designer 的 43 对应 JSON 的 32.25；重新生成后 Designer 应显示 43，`BTN_Confirm.slot.offsets[0]` 等于新的 Position X。按控件名在 JSON 中查找。原有 `resources` 声明、设计尺寸和目标包名均保留。 |
| 重启编辑器，再修改并保存同一蓝图。 | 弹窗仍显示同一源文件，选择「否」即可结束。 |

验证重新生成时，将已回写的 JSON 复制到 `UIBlueprintLayouts/p7_writeback_review.layout.json`。在**副本**中将 `asset.package_path` 改为尚未使用的包名。若贴图已导入而资源仍写作 `source_file` 和 `package_path`，在副本中使用这些已有贴图的 `object_path`，以满足生成入口的 CreateOnly 要求。

```text
AutoBlueprint.GenerateFromFile UIBlueprintLayouts/p7_writeback_review.layout.json
```

预期生成时不会弹回写提示。打开新蓝图，核对字号和按钮位置；再手调并保存一次，弹窗应指向这份副本。

## 4 跳过提示和写入失败

| 操作 | 预期结果 |
| --- | --- |
| 保存后不作编辑，再按一次保存。另做一次修改，等编辑器自动保存。 | 两种情况下均无回写弹窗，JSON 保留原文。 |
| 将关联 JSON 临时设为只读，修改字号、保存并选「是」。 | 提示文件无法更新。重新打开蓝图仍可见新字号，JSON 保留原文。检查后恢复文件可写。 |
| 在测试副本的蓝图中给一个控件改名，保存并选「是」。 | 提示控件与源布局不匹配，JSON 保留原文。 |

## 5 检查记录与本地验收

本地验收只需更新本节。其他文档中的状态如有出入，以本节为准。

| 检查项                                  | 状态  |
| ------------------------------------ | --- |
| 实现提交时的离线回归（8 个 Lua 脚本、4 个 Python 脚本） | 已通过 |
| UE 5.3.2 编译及 RoundTrip 自动化测试         | ✅   |
| 旧 P7 蓝图手动关联，重启后关联仍有效                 | ✅   |
| 保存选「否」仅保存蓝图，选「是」正确回写字号和按钮位置          | ✅   |
| 从副本重新生成，布局一致，新蓝图自动关联副本               | ✅   |
| 生成内部保存、空保存、自动保存跳过提示                  | ✅   |
| 源文件只读或控件改名时保留 JSON，蓝图已保存             | ✅   |
