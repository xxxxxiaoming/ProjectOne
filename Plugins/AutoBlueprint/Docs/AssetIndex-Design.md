# AutoBlueprint 资源索引实现方案

首版方案已确认。首版面向 UE 5.3.2 Win64 Editor，索引项目 `/Game` 下已保存的 `Texture2D`。配套文档见 [实现计划](AssetIndex-Plan.md)。

## 1. 索引文件和布局引用

索引放在项目根目录的 `UIBlueprintResources/AssetIndex.json`，由 Git 管理。布局仍放在 `UIBlueprintLayouts/`。索引用来找资源。工具或 AI 查到合适的纹理后，将它的完整对象路径填进布局的 `resources.<别名>.object_path`。

```json
{
  "version": 1,
  "assets": {
    "/Game/UI/AutoBlueprintTests/P7Cashier/Textures/T_Cashier_DenomKey.T_Cashier_DenomKey": {
      "name": "T_Cashier_DenomKey",
      "object_path": "/Game/UI/AutoBlueprintTests/P7Cashier/Textures/T_Cashier_DenomKey.T_Cashier_DenomKey",
      "type": "Texture2D",
      "properties": {
        "source_file": "Content/UI/Textures/T_Cashier_DenomKey.png",
        "width": 786,
        "height": 292
      }
    }
  }
}
```

- 唯一键为 UE 资产的完整对象路径，跟记录内的 `object_path` 一致。按资产名称检索允许返回多个候选。布局里的 `denom_key` 仍是该布局自用的别名。
- `source_file` 来自纹理的导入记录，只存项目内可解析的相对路径。AI 可以打开它核对画面。本机没有可用源图时，新条目可省略该字段。更新已有记录时，本机缺少源图或无法取得导入数据，不会抹掉现有来源。索引尺寸记录纹理的像素宽高，可取得时写入。
- 按对象路径排序，保持稳定格式。相同输入重复登记或重建时，文件内容保持一致。索引版本独立于布局 Schema v1，后续类型可以扩展各自的 `properties`。

生成器继续按布局原来的两种声明执行。已有纹理使用 `object_path`，待导入纹理使用 `source_file` 和 `package_path`。索引登记与重建只更新索引文件。生成前仍由 UE 校验引用路径存在且对象类型正确。同名候选由源图或完整路径确认。

## 2. 保存成功后增量登记

AutoBlueprint 导入和编辑器手动导入共用处理流程：**纹理包保存成功后，按对象路径新增或更新记录。** 文件第一次需要写入时创建目录和索引，之后读取现有索引再合并。相同路径重复保存只保留一条，重新导入并保存时更新尺寸和可取得的源图路径。

建议在 AutoBlueprint 的 Editor 模块监听 `UPackage::PackageSavedWithContextEvent`。项目的 UnLuaEditor 已用到该委托。实现时用 UE 5.3.2 核对手动导入、保存和 AutoBlueprint 保存的实际触发时机。回调确认正常项目包保存成功，交给索引服务收集该包的纹理记录。Save All 和批量导入可在同一轮合并写入。

只导入到内存、保存失败、自动保存和 cook 均不登记。如果某张纹理已保存而后续 Widget 保存失败，这张纹理仍可登记。索引写入失败要给出独立提示，用户可重试保存或运行重建命令，已落盘的纹理仍可用。

## 3. 重建先预览，再确认

首版提供 Editor 命令 `AutoBlueprint.RebuildAssetIndex`。执行命令后，从已完成扫描的 Asset Registry 收集项目中落盘的 `Texture2D`，再与现有文件计算预览。扫描优先读取 Registry 元数据，需要时才读取具体纹理的导入数据。

| 扫描结果 | 确认后的处理 |
| --- | --- |
| 本地发现新资产 | 新增记录 |
| 本地找到同一路径，元数据有变化 | 显示字段变化，确认后更新 |
| 索引已有路径，但本机未找到 | 在预览中列出，保留记录 |

预览显示新增、更新和本机未找到的数量及路径。用户再次点「确认写入」才保存，包括第一次创建索引。取消时文件原样保留。若预览期间索引文件被 Git 或其他操作更新，重新计算预览，由用户确认新版差异。

如需删除，提供独立的「清理失效索引」操作，展示本机未找到的候选。用户同步分支和 LFS 后，显式选择条目并确认。该操作只移除选中的索引记录，UE 资产由编辑器资产管理流程处理。资产移动或改名后，新路径可登记，旧记录由清理流程处理。

## 4. 多人协作和文件写入

- 写入服务统一处理增量、重建和清理。读取最新索引后合并，在同目录写临时文件，校验后替换原文件。实现阶段验证 Win64 写入或替换失败时原文件保持完整。
- 缺文件和读失败分开处理。索引不存在时允许新建。已有索引遇到损坏、只读或版本不支持时，报告问题并保留原文件。
- 提交索引新增项时，确认对应的 `.uasset` 已在仓库中，或与索引一起通过 Git LFS 提交。源 PNG 可另供美术和 AI 对照。P7 若只共享了 PNG，则继续用原来的导入声明在干净检出中生成纹理，等对应 `.uasset` 可取得后再共享复用布局。

首版用一个 Editor 服务完成读取、收集、预览和写入。未来可由 Lua 调用同一套逻辑。材质索引和引用已有 Widget Blueprint 类属于后续扩展。复用按钮蓝图时需要由布局和构建器显式引用同一个 Widget 类，保留该组件的 UMG 结构和 UnLua 行为。
