# Widget Instance Properties 实现方案

已确认 · UE 5.3.2 Win64 Editor · UnLua 2.3.6 · 基线 `33e0462`。执行顺序见[开发计划](WidgetInstanceProperties-Plan.md)。遵循[项目规范](constitution.md)、[总体架构](Architecture.md)、[资源索引](AssetIndex-Design.md)及[布局回写](LayoutWriteback-Design.md)。

## 1. 复用组件时，哪些值可以不同

收银页引用三次同一个面额按钮。按钮蓝图负责显示金额和响应点击，父布局只设置各自的面额。若默认面额为 1，首个按钮省略配置，其余两个分别填 5、10。修改父布局不得改动按钮类默认对象、按钮蓝图或其他页面。

以下是第二阶段的单个节点片段，父容器的 Slot 按实际布局另填。

```json
{
  "type": "UserWidget",
  "name": "DenomButton_5",
  "is_variable": true,
  "class_path": "/Game/UI/WBP_DenomButton.WBP_DenomButton_C",
  "instance_properties": { "Amount": 5 }
}
```

- `AssetIndex.json` 的 `exposed_properties` 描述组件类对外提供的属性。Agent 只从开发者标记为可复用的组件中自动选择，只填写 `assignable: true` 的属性。
- 布局 Schema v1 在 P9 的 `UserWidget` 节点增加可选的 `instance_properties`，与 `class_path`、原生通用 `properties`、Slot 和 Named Slot 子树分开。旧布局不填仍按原行为生成。P10 的条目类不自动获得实例配置。
- 索引服务于离线发现。执行现有合法布局无需索引或复用标记。C++ 根据真实生成类及当前插件能力重新校验。Lua 沿用隔离环境和流程编排，不执行布局提供的代码。

## 2. 属性发现与赋值能力

索引和生成预检共用同一套反射规则。继承的属性记录实际声明类，默认值取当前组件生成类的 CDO（类默认对象），因此子类覆盖的默认值生效。保留已有类型、分类、Tooltip 和可可靠表达的默认值。

```json
{
  "exposed_properties": {
    "Amount": {
      "type": "int32",
      "declaring_class": "/Script/ProjectOne.DenomButton",
      "default_value": "1",
      "assignable": true
    },
    "ButtonStyle": {
      "type": "E_ButtonStyle",
      "declaring_class": "/Game/UI/WBP_DenomButton.WBP_DenomButton_C",
      "assignable": true,
      "enum_values": [
        { "name": "NewEnumerator0", "display_name": "普通" },
        { "name": "NewEnumerator1", "display_name": "确认" }
      ]
    },
    "TargetTextBlock": {
      "type": "UTextBlock*",
      "declaring_class": "/Script/ProjectOne.DenomButton",
      "assignable": false
    }
  }
}
```

1. 采集项目原生类、蓝图及其自定义父类对外开放的可编辑实例属性。排除 UE 基础类字段、内部控件、只读、临时、弃用、仅编辑器、禁止实例编辑的属性和 `BindWidget`、`BindWidgetOptional`。
2. 符合开放条件但当前不能赋值的属性仍收录为 false。区分开发者公开的 Widget 引用与生成的内部控件成员。移除按 UWidget 类型一律过滤的做法。此次不实现 `widget_ref`、控件引用解析或跨组件引用。
3. `assignable` 随阶段能力变化。复杂属性检查嵌套类型。索引可供查看的默认值字符串不能直接当作布局值。枚举同时给出内部名和稳定的源显示名，过滤隐藏项与引擎哨兵项，布局仅接受内部名。
4. Agent 遇到旧记录没有能力标记时不得推断为可赋值。升级后由开发者确认重建，或随组件保存增量更新。失效索引不绕过实际预检。

## 3. 索引与资源

### 3.1 资产范围

沿用项目共享目录、排除优先、正常保存后合并、重建预览确认和独立清理。主动扩大有效范围仍询问是否立即重建。自动保存、Cook、临时测试资产不得污染共享索引。

| 类型 | 索引信息及边界 |
| --- | --- |
| Texture2D、WidgetBlueprint | 保留现有来源、历史哈希、组件 Metadata、预览及路径语义 |
| Material | 收录范围内所有域，记录实际 `material_domain` |
| MaterialInstanceConstant | 记录继承后的有效域和直接父材质的 `parent` 对象路径。不采集参数或渲染材质预览 |
| StringTable | 记录 `namespace`、`entries_file`。只采集已保存资产的 Key 和源文本，不采集翻译 |

例如 `/Game/UI/Localization/ST_UI.ST_UI` 的主索引属性为

```json
{
  "namespace": "UI",
  "entries_file": "UIBlueprintResources/StringTables/UI/Localization/ST_UI.json"
}
```

独立明细文件按去掉 `/Game/` 的包路径映射，随 Git 管理。

```json
{
  "version": 1,
  "object_path": "/Game/UI/Localization/ST_UI.ST_UI",
  "entries": { "Cancel": "取消", "Confirm": "确认" }
}
```

主索引按对象路径、明细按 Key 稳定排序。只改源文时只重写变更的明细。同名异目录不得相互覆盖。移动和改名登记新路径，旧记录沿用显式清理。重建不因本机缺文件而删除团队记录。

**文件保护策略。** 现有读取器拒绝未知类型和字段。4.1 新建及确认重建采用 v3。旧索引增量保存继续写 v2，不在启动时自动转换。旧工具遇到不支持的版本应停止写入。保存前检查版本、对象身份、预期相对路径及文件快照，临时文件校验后逐文件替换，新增明细先于主记录发布。多文件不承诺原子提交。中断时报告实际写入及待修复路径，重新预览重建可补齐。首版清理仅移除索引记录，孤立明细报告给开发者核对，避免自动删文件。

Python 查询工具保留旧条件，扩展 `--material-domain UI`、`--type StringTable --key Confirm`、`--type StringTable --text 确认`。文本按源文精确匹配，返回表路径、Key 和原文，保留所有同名候选。按范围加载所需明细。缺失、损坏、对象路径不符或越界时返回明确错误和非零退出码，不得当作查询无匹配。

### 3.2 布局资源别名

```json
{
  "resources": {
    "button_bg": { "object_path": "/Game/UI/T_Button.T_Button" },
    "button_mat": { "object_path": "/Game/UI/MI_Button.MI_Button" },
    "ui_text": { "object_path": "/Game/UI/Localization/ST_UI.ST_UI" }
  },
  "instance_properties": {
    "BackgroundTexture": { "resource": "button_bg" },
    "ButtonMaterial": { "resource": "button_mat" },
    "ButtonText": { "string_table": "ui_text", "key": "Confirm" },
    "OptionalIcon": null
  }
}
```

上例并列展示两个层级，实际 `resources` 只放在文档根，`instance_properties` 放在具体组件节点。资源统一按别名解析，不能在实例值内另填资产路径。只有 PNG 允许沿用 `source_file` 与 `package_path` 新导入。材质和字符串表只引用现有资产。校验每个使用点，普通材质属性按声明类校验，Brush 额外要求 UI 域。导出按实际对象路径统一去重，包含原生控件、组件及嵌套字段，只保留仍需显式引用的资源。

## 4. 布局值契约

| 类型 | JSON 规则 |
| --- | --- |
| bool、int32、float、double | 布尔或对应数值，拒绝类型转换、非有限值、越界和整数的小数部分 |
| int64 | 十进制字符串，例如 `"9007199254740993"`。直接解析有符号 64 位整数，拒绝数值字面量、指数及溢出 |
| FString、FName | 字符串。空字符串与缺省分开处理 |
| C++ 枚举、Blueprint Enum | 内部名字符串，如 `"Confirm"` 或 `"NewEnumerator1"`。不接受整数或显示名别称 |
| FVector2D、FMargin | 整体数组，分别按 X/Y、左/上/右/下排列 |
| FColor、FLinearColor | 整体 RGBA 数组。前者为 0–255 字节，后者为线性有限数值，已有字段继续执行各自范围限制 |
| 支持的资产对象引用 | `{"resource":"别名"}`，`null` 主动清空，缺省继承。非引用类型不接受 null |
| FSlateBrush、自定义结构体 | 递归应用已填写的子字段，其他字段保留组件默认值。未知字段报错 |
| FText | 普通字符串、显式本地化身份或字符串表引用，见第 6 节 |
| 数组、Map、Set、类引用 | 第四阶段扩展，格式见第 7 节 |

比较以当前具体类的默认值为准。与默认值相同的属性即使曾显式指定，回写后也省略。没有差异则移除整个 `instance_properties`。例如默认贴图非空而实例为 None 时必须写 null。组件默认值后来变化，重新生成时缺省项随之变化。结构体递归比较，整体数组按完整值比较，FText 比较身份与源文，不能只比较屏幕显示结果。

## 5. FSlateBrush 与原生控件

原生 Image、Button 各状态及其他已有 Brush 使用点与组件共享校验、资源解析、赋值、差异比较和导出逻辑。保留 P4 的 `resource`、`draw_as`、`margin`、`tint` 旧写法。以 UE 5.3.2 实际可编辑字段为验收范围，实施时逐项核对头文件、反射与 Designer，记录每项 JSON 映射、默认值和往返测试，不能只实现以下示例子集。

| 字段组 | 要求 |
| --- | --- |
| 图像与绘制 | 资源、尺寸、所有可编辑 Draw As 模式、Tiling、Mirroring、Margin 及其他实际可编辑图像字段 |
| 色彩 | Tint 保留 Slate 颜色规则与指定色，旧 RGBA 简写兼容 |
| 圆角及描边 | 各角半径、舍入规则、描边颜色、宽度、透明度继承等所有可编辑子字段 |

实例从已有 Brush 值开始。只改 `{"resource":"button_bg"}` 或 `{"resource":null}` 时保持原尺寸。200 × 80 的组件换用 400 × 160 贴图后仍为 200 × 80。显式 `image_size` 优先。原生新建贴图 Brush 未填尺寸时沿用 P4 的可靠纹理尺寸，包括 NullRHI 路径。新建材质 Brush 缺省尺寸沿用控件模板值。不得将运行时缓存及临时渲染对象序列化为资产引用。

### 5.1 第三阶段字段映射

[外观示例](../Examples/instance_appearance.layout.json) 展示原生和组件共享资源。字段按 [UE 5.3 SlateBrush](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/SlateBrush?application_version=5.3) 和 [OutlineSettings](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/SlateBrushOutlineSettings?application_version=5.3) 列出。本机头文件、反射与 Designer 的逐项核对见[验收步骤](WidgetInstanceProperties-Validation.md#43-第三阶段--brush-与-ftext)。

| 原生字段 | JSON 写法 | 新建原生笔刷缺省行为及检查点 |
| --- | --- | --- |
| ResourceObject | resource 为别名或 null | 无资源。允许 Texture2D、UI 域材质和实例。核对替换、清空与去重 |
| ImageSize | image_size 为非负宽高数组 | 贴图取有效尺寸，缺平台数据时回退导入尺寸。其他情况取控件模板尺寸 |
| DrawAs | draw_as 取 Image、Box、Border、RoundedBox、NoDrawType | Image。按状态往返 |
| Tiling / Mirroring | tiling 或 mirroring 取 Horizontal、Vertical、Both，关闭分别用 NoTile、NoMirror | 默认关闭，分别测试每个方向 |
| Margin | margin 为左、上、右、下四个 0–1 数 | 四边 0，测试不对称 Box |
| TintColor | tint 使用下述颜色写法 | 白色。核对颜色规则及指定色 |
| OutlineSettings.CornerRadii | outline_settings.corner_radii 为左上、右上、右下、左下四个非负数 | 构造默认四角 0，测试不同半径 |
| RoundingType | rounding_type 取 HalfHeightRadius 或 FixedRadius | 默认 HalfHeightRadius，测试两种规则 |
| Color / Width | color 使用下述颜色写法，width 为非负数 | 默认轮廓颜色按引擎构造，宽度 0。检查仅改宽度 |
| bUseBrushTransparency | use_brush_transparency 为布尔值 | 默认 false，测试开关与透明度 |

Brush 的 tint 和 outline_settings.color 可用 0–1 RGBA 数组、有限浮点数对象 `{"specified":[2,0,0,1]}`、`"Foreground"`、`"SubduedForeground"` 或 `"UseStyle"`。方案 A 取消 `color_table`。已关联源文件也在重建树之前检查，遇到旧配置必须先由用户改写。禁止根据当前主题自动转换。

UE 5.3.2 原生复制与持久化无法可靠保留 ColorTableId，见 [BugWall 第 9 项](BugWall.md)。比较只在副本规范化色表规则的非活动通道，以公开相等运算检查引用，不解析表名。原生 Brush 与类默认值相同才省略整个 Brush，组件只输出相对类默认值的差异。任何需要写出的色表引用使整份导出或回写失败，保真复核仍检查重建结果。若 UE 已把引用改成默认值且没有原始配置，无法恢复或区分历史操作。

组件从当前值开始逐字段应用，导出按具体类默认值递归省略相同字段。原生笔刷显式设置后按完整值导出。未提供笔刷时保持控件默认样式。

Image、Border 使用 brush，Button 使用 style 下的 normal、hovered、pressed、disabled。ListView 和 TreeView 的 background_brush 与旧 background_color 互斥。SafeZone 自身没有笔刷，原先被忽略的 brush 会在预检报错，需要背景时使用 Border 子控件。

## 6. FText 与本地化

原生 TextBlock 和组件属性共用三种写法。下例为不同属性的值。

```json
{
  "PlainTitle": "U_本班得分",
  "PurchaseText": { "namespace": "Shop", "key": "ConfirmPurchase", "source": "确认购买" },
  "ConfirmText": { "string_table": "ui_text", "key": "Confirm" }
}
```

显式身份保留源文、命名空间及 Key，检查跨包复制时 UE 添加的包命名空间。表引用校验实际资产类型和 Key，导出仍指向同一张表。拒绝混用两种对象形式。仅支持有资产路径的字符串表。切换编辑器语言不能把当前翻译写回原文。翻译收集、编译和切换交给 UE。

未来 Agent 查询确认无匹配且文本需要本地化时，写一次 `U_` 前缀并在总结列出控件和原文。数字、时间、金额占位符和纯符号等无需添加。有歧义时询问，查询失败时报告错误。插件本身不增删前缀、不创建或改写字符串表。本次不开发 Agent Skill。

## 7. 第四阶段协议

第四阶段采用 [AssetIndex v3 公共类型定义](AssetIndex-v3.md)，兼容读取 v1、v2。4.1 只收录描述和可表达的默认值。以下布局输入及还原能力按 4.2 至 4.4 分步实现。索引按完整类型路径共享结构，组件分别记录默认值。布局继续使用可读成员名，插件在内存中解析真实反射名称，布局版本不变。

索引采集在 CollectDefaultValue 中检查已编码的 Brush，和读取索引共用 ValidateIndexBrush。成员或元素无法表达时，逐层放弃所属顶层属性的默认值，其他属性及同批资产继续登记。不会修改组件值、截断数值或移除个别元素。布局生成、回写及独立导出的 Brush 处理保持第三阶段规则，仍禁止 color_table。

4.1 按类型收录 Struct、Array、Set、Map、Class，均不开放布局赋值。成员已有赋值能力时也不得跳过父属性的限制。预检检查 CanAssign，回写及独立导出对有差异但不能赋值的属性保留 INSTANCE_PROPERTY_SKIPPED 提示。

- C++ 和蓝图结构体按真实反射字段递归验证。蓝图成员需要验证内部名与可读名映射。索引附可赋值成员及元素类型，拒绝字段名歧义。
- TArray 按顺序，TSet 去重后稳定输出，TMap 统一使用键值对数组，包括非字符串键。输入重复键或集合重复值报错，容器按整体替换与比较，空数组明确清空。容器内的结构体从元素类型默认值构建，不按旧下标合并。遵守 UE 实际允许的嵌套形式及布局大小和深度限制。
- `TSubclassOf` 表达类而非控件实例。蓝图类通过资源别名解析已存在的蓝图资产再取得生成类，原生类用 `/Script/模块.类名`。校验基类、抽象限制与循环依赖。P9 节点自身的 `class_path` 保持原协议。
- 不支持的嵌套成员不得静默丢弃。以能独立还原的最小字段为跳过单位，容器不能完整表达时跳过整个容器。未支持的 Widget 实例引用始终不可赋值。

## 8. 生成、回写与失败处理

**JSON → 蓝图。** 先完成结构和语义预检，再导入或创建资产。按 JSON 路径定位不存在、不可编辑、不支持、类型或范围错误、无效引用及非法枚举。任一失败均阻止生成。解析后在父 WidgetTree 的组件模板上赋值，再编译保存。不得修改 CDO、执行任意 Setter 或启动游戏 Lua。保持一次 Build 一个 UI 和一个目标包，已有目标受 CreateOnly 保护。独立记录 PNG 导入及部分保存结果，不隐式回滚已保存资产。

**蓝图 → JSON。** 从已编辑的模板读取，复用整树回写与独立导出的候选文档构建、还原校验及文件保护。对不支持且偏离默认值的公开实例属性，跳过并逐项记 Warning。与默认值一致时静默省略。其余差异正常写入。还原比较只能豁免诊断中逐项列明的跳过路径，不能整体忽略组件。支持的属性意外序列化失败、树或 Slot 不可表达、旧绑定不符、目标冲突、并发修改、只读等仍使整个操作失败。

| 结果 | 用户可见行为 |
| --- | --- |
| 完整成功 | 沿用原有成功反馈，日志记录目标及计数 |
| 部分成功 | 文件发布成功后统一弹窗。明确布局已更新、哪些内容无法还原及需手动恢复。无需再确认 |
| 失败 | 原 JSON 不变，独立导出不创建目标。已保存蓝图不回滚，不误报部分成功 |

例如将 Amount 从 5 改到 10，同时改动暂不支持的 ClickSounds。成功发布后 JSON 保留 10，日志和弹窗列出 ClickSounds。重新生成需要手动补回音效。每条日志使用 `INSTANCE_PROPERTY_SKIPPED`，记录蓝图、控件、属性路径、类型和原因。汇总记录文件路径、已写及跳过数。弹窗和日志说明随编辑器中英文切换，保留原始路径和诊断码。拒绝回写仍保留原 JSON，索引独立更新。
