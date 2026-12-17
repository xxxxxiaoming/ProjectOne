# AutoBlueprint 资源索引验证

目标环境为 UE 5.3.2 Win64 Development Editor、UnLua 2.3.6。第一阶段只登记 Texture2D。请在测试工作区操作，先记录现有索引、配置与测试资产的状态。第 5 节是唯一需要更新的验收记录。

## 1. 编译与自动化

关闭编辑器，重新编译 ProjectOneEditor 并启动。在项目根目录运行离线测试。

```sh
python Plugins/AutoBlueprint/Scripts/Tests/asset_index_test.py
```

在 UE Output Log 中逐组运行，等待上一组结束再开始下一组。另用 `-NullRHI` 运行 AssetIndex 和 P4.SaveReloadAndLua，核对导入尺寸。交互弹窗和视觉检查使用正常渲染。

```text
Automation RunTests AutoBlueprint.AssetIndex
Automation RunTests AutoBlueprint.P4
Automation RunTests AutoBlueprint.P5.NestedSaveReload
Automation RunTests AutoBlueprint.P6
Automation RunTests AutoBlueprint.LayoutWriteback
```

- `Scope` 检查包含、排除、目录边界、临时资产和 P7/P9 样例。混合测试前后比较 `Config/DefaultGame.ini` 和 `UIBlueprintResources/AssetIndex.json`，后者原先不存在时仍应不存在。
- `StoreAndRebuild` 在 Saved 下的独立临时目录检查首次写入、重复写、同名资源、过期快照、历史哈希、空扫描、只读、损坏及未知版本。
- `P4.SaveReloadAndLua` 重新加载已导入的 PNG，核对项目相对路径、MD5 与 8 × 8 尺寸。再重建正式索引，P4、P5、P6 带随机 GUID 的测试目录均不应出现。

## 2. 接入已有项目和增量保存

1. 用已有贴图且无索引的测试工作区。打开 Project Settings → Plugins → AutoBlueprint。默认包含 `/Game/UI/`。在设置页点「重建资源索引」，或运行 `AutoBlueprint.RebuildAssetIndex`。核对新增数量与路径，取消不应创建文件。再次执行并确认，检查项目根目录的 `UIBlueprintResources/AssetIndex.json`。重建无需重新导入或保存资产，旧资产没有导入记录时允许缺少来源字段。
2. 再重建一次，预览无变更，确认后索引 SHA-256 和修改时间保持不变。PowerShell 可用 `Get-FileHash UIBlueprintResources/AssetIndex.json` 对比文件。检查 UE 资产、源图、布局均未被重建命令修改。
3. 在项目内创建测试 PNG 副本，用 Content Browser 导入到 `/Game/UI/IndexReview/`。仅在内存导入、自动保存、失败保存和 Cook 不登记。正常保存后等一次编辑器 Tick，再检查来源、历史 MD5、宽高和对象路径。批量导入两张并 Save All，检查两条记录。索引丢失时首次保存应创建文件。
4. 暂停对测试 PNG 的 Auto Reimport。修改原图但不重新导入，重建仍保留导入时的哈希。暂时移走 PNG 重建，已有来源保留。放回后手动 Reimport，正常保存后才更新哈希。没有有效历史 MD5 时不写 `source_hash` 和 `hash_algorithm`，项目外绝对路径不会写入。
5. 用插件导入测试布局，确认与手动导入采用相同字段。可在隔离目录中让 Widget 的目标目录被同名普通文件占用，贴图目标使用独立可写目录。确认贴图保存成功而后续 Widget 保存失败时，贴图记录仍保留。若预检提前拒绝了任务，该次不计入部分失败验证。

## 3. 多人协作、配置与异常

| 操作 | 预期 |
| --- | --- |
| 一行一个目录，增加包含目录，排除 `/Game/UI/IndexReview/`，点击应用 | 排除优先，按目录及总数预览。取消不改配置或索引。确认只移除此次超出范围的记录。重启检查配置，`/Game/UIBackup/` 不随 `/Game/UI/` 收录。 |
| 用 Git 同步一份缩小范围的配置 | 启动、普通保存、重建都保留范围外旧记录。可用清理入口单独移除。 |
| 在测试工作区模拟缺失两个资产，或移动、重命名资产 | 重建列出缺失项且保留旧记录。即使扫描为空也不清空。新路径可登记。无法读取但仍存在的包不能按缺失清理。 |
| 运行 `AutoBlueprint.CleanAssetIndex` | 默认不勾选。先取消，再勾选一项确认。只移除所选记录，保留实际资产。预览后恢复的资产不得被当成缺失删除。 |
| 重建预览打开时从外部修改索引或目录配置 | 点击确认后废弃旧预览，重新确认新差异。增量保存须合并其他人新增的记录。对变化的属性展示前后值。 |
| 临时将索引设为只读、损坏 JSON、重复键、未知版本或用 Win64 文件锁阻止替换 | 操作失败，有路径和原因。原文件不变，无遗留临时文件。普通贴图保存成功时在 Output Log 查索引警告，重启可加载贴图。恢复原文件后重试。 |

## 4. P7 复用、语言切换与清理

使用 [P7 布局](../../../UIBlueprintLayouts/p7_cashier.layout.json) 的副本 `UIBlueprintLayouts/index_p7.layout.json`。若贴图或蓝图已存在，先给副本的所有导入包和目标蓝图指定未使用的包名。保持源图路径。已有 P7 资产也可直接重建后查询。

```text
AutoBlueprint.GenerateFromFile UIBlueprintLayouts/index_p7.layout.json
```

在项目根目录运行以下命令。仓库当前银色键帽为 786 × 292。先按完整路径检索，同名或同哈希应返回所有匹配项。

```sh
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --source Content/UI/Textures/T_Cashier_DenomKey.png
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --type Texture2D --name T_Cashier_DenomKey --directory /Game/UI
python Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py --hash 10ce7ee28d0ec66abc46e1d3028673f9
```

1. 将索引单独复制到没有 UE 和资产的目录，用 `--index <文件路径>` 指定副本。相同查询结果应一致。`--object-path` 可精确筛选。无匹配输出 `[]`，索引缺失或损坏应向 stderr 报错且退出码非零。
2. 再另存为 `index_p7_reuse.layout.json`，给蓝图换新包名。逐条把导入声明替换成选定的 `{"object_path":"完整对象路径"}`，保留局部别名。用同一生成命令指定新文件。报告中所有贴图均复用，贴图文件内容不变。检查收银界面外观。
3. 在 Editor Preferences → Region & Language 切换 English 和简体中文。分别重新打开索引设置、重建、清理，检查说明、按钮、确认及错误信息。检查 Content Browser 的导出菜单和悬停提示、导出表单、同名错误、`BindLayout` 文件选择和跨包确认。修改关联蓝图保存，确认提示和只读失败提示使用当前语言。控件名、路径和诊断码不翻译。操作样例见[布局回写验证](LayoutWriteback-Validation.md)。
4. 恢复 Auto Reimport 和文件属性。只删除本次创建的测试资产、布局副本和临时文件，按测试前备份恢复配置与索引，保留其他人的改动。正式使用时核对并一同提交共享索引、对应资产和配置。

## 5. 检查记录与本地验收

### 第一阶段 · Texture2D

| 检查项 | 状态 | 记录 |
| --- | --- | --- |
| 离线回归 | ✅ | 本地通过 8 个 Lua 和 5 个 Python 测试脚本。离线查询可独立运行，并返回同哈希的全部匹配项。 |
| UE 编译及自动化 | ✅ | UE 5.3.2 Win64 Development Editor 编译通过。D3D12 通过 15 项，`-NullRHI` 通过 3 项。核对 8 × 8 PNG 的项目相对路径、MD5 和尺寸，并确认自动化与正式索引隔离。 |
| 首次接入、增量及历史哈希 | ✅ | 首次重建登记 11 张贴图。Content Browser、批量保存和插件导入均登记预期字段，自动保存、失败保存和 Cook 均保留原索引。手动 Reimport 并保存后更新 MD5。Widget 保存失败时，已保存贴图的索引记录仍在。 |
| 配置、重建、清理和文件保护 | ✅ | 核对重启后的目录配置、缺失资产与空扫描、按项清理、过期预览刷新及并发记录合并。重建无差异时索引 SHA-256 和修改时间一致。只读、损坏 JSON、重复键、未知版本及 Win64 文件锁均保留索引原文件。 |
| P7 贴图复用 | ✅ | 查询银色键帽得到 786 × 292。新蓝图复用 11 张贴图，Designer 外观通过。重复生成返回 `ASSET_ALREADY_EXISTS`，贴图及蓝图的 SHA-256 一致。 |
| 编辑器中英文切换 | ✅ | 实查索引设置、重建、清理、导出菜单和悬停提示、导出表单、`BindLayout` 和跨包确认。整树回写及只读提示随当前语言显示，控件名、路径和诊断码保留原值。 |

第二阶段尚未开发。
