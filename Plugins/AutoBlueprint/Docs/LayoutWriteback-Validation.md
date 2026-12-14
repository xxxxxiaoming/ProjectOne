# AutoBlueprint 布局回写验证

适用 UE 5.3.2 Win64 Editor。第一阶段已通过本地验收。第二阶段验证未关联蓝图的独立导出，范围见[布局回写方案](LayoutWriteback-Design.md)第 4、6 节。执行第 1 节和第 2.1 节，在第 5 节记录结果。第 2.2 至 4 节保留第一阶段的回归步骤。

## 1 编译与自动化测试

编译 `ProjectOneEditor`（Development Editor / Win64），启动编辑器，在 Output Log 执行：

```text
Automation RunTests AutoBlueprint.LayoutWriteback
Automation RunTests AutoBlueprint.P4.SaveReloadAndLua
```

逐条执行，等上一条结束后再执行下一条。三个测试均应显示 Success。

- `LayoutWriteback.ExportNewLayout` 在内存中手工创建并编译一份未关联蓝图，测试尺寸来源、错误输入、拒绝覆盖、重新生成与可选关联。测试结束清理它创建的 JSON。
- `LayoutWriteback.RoundTrip` 使用临时 JSON，检查字号、SizeBox 取消覆盖与显式 0、Canvas 负边距，以及新增、改名、换父容器、重排和删除。未保存的修改、固定锚点负宽度、文本描边和不支持的控件应阻止覆盖。
- `P4.SaveReloadAndLua` 重载使用两张贴图的蓝图，将图片换成按钮的背景，检查候选 JSON 只引用当前贴图，多个按钮状态共用同一条资源记录。此步骤不改写 P4 文件。

## 2 导出与关联

### 2.1 第二阶段 · 从手工蓝图导出

1. 手工创建 `/Game/UI/AutoBlueprintTests/WBP_Manual`。根节点用 CanvasPanel，添加 TextBlock 和 Image。设置文本、字号、位置、变量标记，选择一张已保存的项目 Texture2D，Brush 的 Image Size 与贴图尺寸一致。Designer 选 Custom，设为 960 × 640，编译并保存。
2. 在内容浏览器中右键该蓝图，选择「导出布局 JSON…」。核对宽高已自动填写且只读。先取消，确认没有新文件。再次打开，文件名填 `manual.layout.json`，目标包名填 `/Game/UI/AutoBlueprintTests/WBP_Manual_Copy`，选择「导出」。
3. 检查 `UIBlueprintLayouts/manual.layout.json`。核对版本 1、目标包、设计尺寸、控件树、Slot 和贴图的 `object_path`。此时尚未生成目标蓝图。再次导出同名文件，应提示换名，原文件字节不变。仅修改并保存源蓝图应无回写提示。
4. 将 Designer 模式切换到 Fill Screen，编译保存，另选新文件和新目标。留空或输入 0 应被拒绝，填写 800 × 600 后应正确写入 `design`。分别尝试 `../bad.json`、已存在的包、添加 ProgressBar 后导出，均应失败且不留下新 JSON 或临时文件。移除测试控件并恢复自定义尺寸。
5. 在 Output Log 执行下方命令。打开新蓝图，对比层级、顺序、Slot、文本、字号、变量标记、设计尺寸和贴图。新蓝图修改保存时应提示回写 `manual.layout.json`，选择「否」。

```text
AutoBlueprint.GenerateFromFile UIBlueprintLayouts/manual.layout.json
```

6. 验证可选关联。执行下方命令并选择 `manual.layout.json`。确认关联，保存源蓝图，首次回写选「否」。重启后修改源蓝图字号，保存选「是」。核对 JSON 字号更新，目标包名仍为 `WBP_Manual_Copy` 对应的完整包名。若手动改掉文件中的目标包名，再次回写应被拒绝。

```text
AutoBlueprint.BindLayout /Game/UI/AutoBlueprintTests/WBP_Manual /Game/UI/AutoBlueprintTests/WBP_Manual_Copy
```

测试时使用未占用的名称。若上面的名称已存在，请一并替换命令中的路径。两份蓝图都关联后，请注意确认回写时会以当前操作的蓝图为准。

### 2.2 第一阶段 · 关联已有 P7 蓝图

打开已有的 P7 收银界面蓝图。在 Output Log 执行以下命令，选择项目中的 `UIBlueprintLayouts/p7_cashier.layout.json`，然后保存蓝图。这次如弹窗，先选「否」。

```text
AutoBlueprint.BindLayout /Game/UI/AutoBlueprintTests/P7Cashier/WBP_P7_CashierMain
```

命令参数和 JSON 中的 `asset.package_path` 都应是实际蓝图的包名。若本地验证用的是 `_V2`，请使用对应的包名和布局文件。从 `UIBlueprintLayouts/` 下的文件新生成的蓝图会自动关联，可直接从第 3 节开始。

## 3 在 Designer 验证两种保存选择

| 操作 | 预期结果 |
| --- | --- |
| 记下 JSON 中 `TXT_Paid` 的原字号。在 Designer 改为另一个值并保存，在弹窗核对路径，选「否」。 | 重新打开蓝图能看到新字号。和本次保存前相比，JSON 文件字节一致。 |
| 再将 Designer 字号改为 43（若当前已是 43，先改为其他值），将 `BTN_Confirm` 的 Canvas Slot 的 Position X 增加 10。保存并选「是」。 | `TXT_Paid.properties.font_size` 保存 UE 原生字号。项目使用默认 72 DPI 时，Designer 的 43 对应 JSON 的 32.25；重新生成后 Designer 应显示 43，`BTN_Confirm.slot.offsets[0]` 等于新的 Position X。按控件名在 JSON 中查找。设计尺寸和目标包名保留。 |
| 在画布里新增 VerticalBox 和两个 TextBlock，改名并交换顺序。把其中一个移到另一个容器，删除另一个。分次保存，每次选「是」。 | 每次核对 `root` 中的名称、顺序、父节点和 Slot。被删除的节点不再出现。 |
| 将一张 Image 换为另一张已保存的项目 Texture2D，Brush 的 Image Size 与贴图尺寸一致。让两个控件使用同一贴图，保存选「是」。 | 通过控件的 `brush.resource` 查找 `resources`，应指向新图的 `object_path`。相同贴图只有一条记录，无人使用的旧图不再列出。 |
| 重启编辑器，再修改并保存同一蓝图。 | 弹窗仍显示同一源文件，选择「否」即可结束。 |

验证重新生成时，将已回写的 JSON 复制到 `UIBlueprintLayouts/p7_writeback_review.layout.json`。在**副本**中将 `asset.package_path` 改为尚未使用的包名。回写后的贴图已使用 `object_path`，保留这些引用。

```text
AutoBlueprint.GenerateFromFile UIBlueprintLayouts/p7_writeback_review.layout.json
```

预期生成时不会弹回写提示。打开新蓝图，核对层级、顺序、字号、按钮位置和换图结果；再手调并保存一次，弹窗应指向这份副本。

## 4 跳过提示和写入失败

| 操作 | 预期结果 |
| --- | --- |
| 保存后不作编辑，再按一次保存。另做一次修改，等编辑器自动保存。 | 两种情况下均无回写弹窗，JSON 保留原文。 |
| 将关联 JSON 临时设为只读，修改字号、保存并选「是」。 | 提示文件无法更新。重新打开蓝图仍可见新字号，JSON 保留原文。检查后恢复文件可写。 |
| 在测试副本中给 `TXT_Paid` 设置 Font → Outline Settings → Outline Size 为 3，保存并选「是」。 | 提示包含控件路径和 `Font.OutlineSettings`，JSON 字节不变，蓝图仍保留描边。 |
| 恢复描边，新增 ProgressBar 并保存，选「是」。 | 提示包含控件名和 ProgressBar，整个 JSON 字节不变。 |

## 5 检查记录与本地验收

本地验收只需更新本节。其他文档中的状态如有出入，以本节为准。

### 第二阶段 · 未关联蓝图导出新文件

| 检查项 | 状态 |
| --- | --- |
| 离线回归（8 个 Lua 脚本、4 个 Python 脚本） | 已通过 |
| UE 5.3.2 编译、ExportNewLayout、RoundTrip、P4.SaveReloadAndLua | 待本地验证 |
| 右键导出、取消、自定义尺寸和手填尺寸，源蓝图不自动关联 | 待本地验证 |
| 文件冲突、越界路径、目标包冲突和不支持的控件均安全拒绝 | 待本地验证 |
| 从导出文件重新生成，核对控件树、关键属性和贴图 | 待本地验证 |
| 显式关联源蓝图，重启后回写保留目标包名，拒绝目标不匹配 | 待本地验证 |

### 第一阶段 · 已关联蓝图的整树回写

| 检查项 | 状态 |
| --- | --- |
| 离线回归（8 个 Lua 脚本、4 个 Python 脚本） | ✅ |
| UE 5.3.2 编译、RoundTrip 和 P4.SaveReloadAndLua | ✅ |
| P7 关联、重启、选「否」及各类跳过提示 | ✅ |
| 选「是」回写增删、改名、重排、换父容器和外观 | ✅ |
| 换图、引用去重与清理，副本重新生成一致 | ✅ |
| 只读、不支持的控件或属性阻止整次覆盖，蓝图已保存 | ✅ |

### 首版 · 历史记录（当时尚不支持改名）

| 检查项                                  | 状态  |
| ------------------------------------ | --- |
| 实现提交时的离线回归（8 个 Lua 脚本、4 个 Python 脚本） | 已通过 |
| UE 5.3.2 编译及 RoundTrip 自动化测试         | ✅   |
| 旧 P7 蓝图手动关联，重启后关联仍有效                 | ✅   |
| 保存选「否」仅保存蓝图，选「是」正确回写字号和按钮位置          | ✅   |
| 从副本重新生成，布局一致，新蓝图自动关联副本               | ✅   |
| 生成内部保存、空保存、自动保存跳过提示                  | ✅   |
| 源文件只读或控件改名时保留 JSON，蓝图已保存             | ✅   |
