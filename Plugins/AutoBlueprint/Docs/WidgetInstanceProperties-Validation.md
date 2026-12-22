# Widget Instance Properties 验收

配套[实现方案](WidgetInstanceProperties-Design.md)和[开发计划](WidgetInstanceProperties-Plan.md)。验收状态以第 5 节为准。第一阶段只扩展资源索引和解析，现有 Image 等控件的贴图字段仍只接受 Texture2D。

## 1. 离线回归

从项目根目录运行，使用 Lua 5.4 和带 jsonschema 的 Python 3。PowerShell 示例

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

其中 `asset_index_test.py` 使用临时索引和表明细，检查 v1/v2 读取、旧查询条件、材质域、同文多个 Key、重复字段、身份错配和非法路径等。

## 2. UE 编译与自动化

编译 UE 5.3.2 Win64 Development Editor。使用正常渲染打开工程，在 Output Log 中逐组执行，等上一组完成后再运行下一组。

```text
Automation RunTests AutoBlueprint.InstanceResources
Automation RunTests AutoBlueprint.AssetIndex
Automation RunTests AutoBlueprint.P4
Automation RunTests AutoBlueprint.P6
```

- `InstanceResources.TableFiles` 在 Saved 的临时目录读 v1，预览后写 v2。验证旧记录保留、仅变更明细、大小写不同的 Key、过期确认、缺失修复及损坏文件保护。
- `InstanceResources.ResourceUses` 用内存资产检查材质实例的父级、UI 与 Surface 域、两个别名引用同一对象、报告类型及 Image 误用字符串表。不得创建目标蓝图。
- 比较运行前后的 `Config/DefaultGame.ini`、`UIBlueprintResources/`，自动化不应改动共享文件。

## 3. 保存、重建与查询

在独立测试工作区备份原索引、明细和设置，保留一份含贴图和蓝图的 v1 索引。手动测试使用收录范围内的普通目录，例如 `/Game/UI/IndexCheck/`，避开自动化排除目录。

1. 仅启动编辑器，确认未自动改写 v1。执行 `AutoBlueprint.RebuildAssetIndex`，检查升级提示后取消，文件保持不变。再次预览并确认，核对主文件版本为 2，旧记录、历史哈希和组件信息保留。首次正常增量写入也会升级版本。
2. 创建并保存 UI 和 Surface 两个材质，分别建立材质实例。核对索引中实例的 `parent` 是直接父级，`material_domain` 是继承后的域。排除目录的资产不应新增记录。
3. 在 A、B 子目录各建一张 ST_UI，各添加 Confirm、Accept 两个 Key，源文均为“确认”。保存后核对两条 `entries_file` 各指向自己的 JSON。重启后执行以下查询。

```powershell
$query = "Plugins/AutoBlueprint/Scripts/Tools/query_asset_index.py"
python -X utf8 $query --directory /Game/UI/IndexCheck/ --material-domain UI
python -X utf8 $query --directory /Game/UI/IndexCheck/ --type MaterialInstanceConstant --material-domain Surface
python -X utf8 $query --directory /Game/UI/IndexCheck/ --type StringTable --text 确认
python -X utf8 $query --directory /Game/UI/IndexCheck/ --key Confirm --text 确认
```

前两条分别返回 UI 域资产、Surface 域实例。后两条分别返回 4 条和 2 条候选，包含表路径、Key 和源文。修改 A 表 Confirm 为“确定”并保存，只有 A 表明细应变化。切换中英文后重建，核对源文不随显示语言变化。

## 4. 写入保护与清理

仅在测试副本操作。每项前后用 `Get-FileHash` 核对相关文件，测试后恢复权限和内容。

| 操作 | 预期 |
| --- | --- |
| 移走一份明细，执行文本查询，再重建 | 查询非零退出并报告路径。重建列出待补文件，取消不写，确认后恢复。无匹配的正常查询返回空列表 |
| 替换明细的 object_path 或破坏 JSON | 查询失败，不输出部分候选。重建拒绝覆写，恢复备份再试 |
| 打开预览后从外部修改索引、明细或目录设置 | 旧确认失效，重新预览或报告文件异常，不能直接覆盖 |
| 移走两份明细，在预览后锁定其中一个目标目录使其无法写入 | 若先写成功了一份，提示已发布文件和失败路径。主索引不得提前引用未写完的明细。解除限制后重新预览补齐 |
| 将待更新文件设为只读后保存资产 | 资产仍保存，日志记录写入失败。恢复可写后重建 |
| 移动表并重建，执行 AutoBlueprint.CleanAssetIndex | 新路径被登记。旧记录经勾选确认才移除，日志列出保留的旧明细，不自动删除文件 |

结束后仅移除本次测试创建的资产和明细，恢复测试前的索引和目录配置，核对 Git 差异。

## 5. 检查记录与本地验收

### 第一阶段 · 资源索引与管理

| 检查项 | 状态 | 结果 |
| --- | --- | --- |
| 离线回归 | ✅ | 本地 8 个 Lua 5.4.4 和 5 个 Python 脚本均成功退出。资源索引 12 项中 11 项通过，符号链接用例因 Windows 权限跳过。同一越界路径检查用目录联接补验通过。 |
| UE 编译与自动化 | ✅ | UE 5.3.2 Win64 Development Editor 编译通过。D3D12 下 InstanceResources 2 项、AssetIndex 3 项、P4 5 项、P6 5 项通过。P4 首轮有 1 项报 `Brush.ImageSize.X` 无法复现，重启后单项及整组复跑均通过。自动化前后共享配置、索引和明细文件一致。 |
| 索引升级、增量保存与重建 | ✅ | 编辑器启动和取消预览均保留 v1。确认重建和首次正常保存各自将 v1 升级至 v2，保留 2 条贴图记录的 MD5 和 1 条蓝图记录。核对 UI、Surface 材质、实例直接父级和继承域、排除目录，以及两张同名表各自的明细路径。 |
| 离线查询与源文更新 | ✅ | 重启后查询得到 3 个 UI 域资产、1 个 Surface 实例、4 条同文候选及 2 条 Confirm 候选，无匹配返回空数组。修改 A 表 Confirm 仅更新 A 表明细。切换中英文并重建，源文和索引均保持原样。 |
| 写入保护、恢复与清理 | ✅ | 缺失明细可取消或重建恢复。身份错配和损坏 JSON 均拒绝覆写。外部修改索引、明细或目录设置后，旧确认失效并刷新预览。部分写入失败时提示已写和失败路径，主索引保持原样，解除限制后重建补齐。明细只读时资产仍保存，日志记录失败路径。移动后新路径已登记，取消清理保留旧记录，勾选确认后只移除旧记录。资产和明细文件保留，日志列出保留的旧明细。 |
