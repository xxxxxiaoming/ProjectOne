# AssetIndex v3 公共类型定义

4.1 已实现索引读写和离线查询，待 UE 实测。4.2 至 4.4 的布局赋值仍在计划中。v3 只改变 `UIBlueprintResources/AssetIndex.json`，布局版本、资产路径、预览和字符串表明细格式保持原样。Agent 通过索引了解输入格式，生成和回写时插件以 UE 当前加载的类和结构体为准。

## 1. 两个组件共用一种商品数据

以下是完整的示例索引。商品卡片默认价格为 10，购物车条目默认价格为 20。两个组件都使用同一个 ProductInfo，货币信息由它引用的 Money 描述。

[共用测试文件](../Scripts/Tests/Fixtures/AssetIndex-v3.json)中的顶层复杂属性均为 assignable=false。成员的 true 只说明该基础类型已有赋值能力，不能绕过上层限制。

```json
{
  "version": 3,
  "types": {
    "/Script/ProjectOne.Money": {
      "kind": "struct",
      "name": "FMoney",
      "members": {
        "Price": {
          "type": "float",
          "assignable": true
        },
        "Currency": {
          "type": "FName",
          "assignable": true
        }
      }
    },
    "/Script/ProjectOne.ProductInfo": {
      "kind": "struct",
      "name": "FProductInfo",
      "members": {
        "Cost": {
          "type": "FMoney",
          "kind": "struct",
          "type_ref": "/Script/ProjectOne.Money",
          "assignable": false
        },
        "Stock": {
          "type": "int32",
          "assignable": true
        }
      }
    }
  },
  "assets": {
    "/Game/UI/WBP_Card.WBP_Card": {
      "name": "WBP_Card",
      "type": "WidgetBlueprint",
      "object_path": "/Game/UI/WBP_Card.WBP_Card",
      "is_reusable": true,
      "properties": {
        "class_path": "/Game/UI/WBP_Card.WBP_Card_C",
        "exposed_properties": {
          "ProductInfo": {
            "type": "FProductInfo",
            "kind": "struct",
            "type_ref": "/Script/ProjectOne.ProductInfo",
            "declaring_class": "/Game/UI/WBP_Card.WBP_Card_C",
            "assignable": false,
            "defaults": {
              "Cost": {
                "Price": 10,
                "Currency": "CNY"
              },
              "Stock": 100
            }
          },
          "Variants": {
            "type": "TArray<FProductInfo>",
            "kind": "array",
            "assignable": false,
            "declaring_class": "/Game/UI/WBP_Card.WBP_Card_C",
            "element": {
              "type": "FProductInfo",
              "kind": "struct",
              "type_ref": "/Script/ProjectOne.ProductInfo",
              "assignable": false
            }
          }
        }
      }
    },
    "/Game/UI/WBP_CartItem.WBP_CartItem": {
      "name": "WBP_CartItem",
      "type": "WidgetBlueprint",
      "object_path": "/Game/UI/WBP_CartItem.WBP_CartItem",
      "is_reusable": true,
      "properties": {
        "class_path": "/Game/UI/WBP_CartItem.WBP_CartItem_C",
        "exposed_properties": {
          "ItemInfo": {
            "type": "FProductInfo",
            "kind": "struct",
            "type_ref": "/Script/ProjectOne.ProductInfo",
            "declaring_class": "/Game/UI/WBP_CartItem.WBP_CartItem_C",
            "assignable": false,
            "defaults": {
              "Cost": {
                "Price": 20,
                "Currency": "CNY"
              },
              "Stock": 2
            }
          }
        }
      }
    }
  }
}
```

待 4.2 实现后，卡片布局预期只需填写 `{"instance_properties":{"ProductInfo":{"Cost":{"Price":8.5}}}}`。生成后货币仍为 CNY，库存仍为 100，购物车条目不受影响。改回 10 后，若其余值都等于组件默认值，回写省略 ProductInfo。

## 2. 读取和校验

根对象只含整数 version、对象 types 和 assets，后两者即使为空也保留。沿用[现有资产字段](WidgetInstanceProperties-Design.md#3-索引与资源)及五种资产类型。只有 WidgetBlueprint 的 properties.exposed_properties 扩充描述。按层校验允许的字段、必填项和值类型，拒绝重复 JSON 键、未知字段和未知版本，防止读写时遗失数据。

- types 的键用 UE 结构体完整对象路径。原生用 `/Script/模块.反射名`，蓝图结构体用 `/Game/UI/ST_Product.ST_Product`。不拼接生成类后缀。以路径区分同名类型，拒绝只差大小写的冲突。每项只含 kind（固定 struct）、name（类型名）和 members（可读成员名到描述的映射）。
- 组件属性必填 type、declaring_class 和布尔 assignable，沿用 v2 可选 category、tooltip、default_value（文本）和 enum_values 的规则。嵌套描述必填 type 和 assignable，枚举可附 enum_values。基础类型与已有 Brush、FText 沿用原处理。无法表示的类型只描述其类型并标记不可赋值，不伪造可用成员。
- 下表规定复杂描述在通用字段之外的必填项。子描述递归遵循同一规则。仅展开 UE 允许的组合，引用目标必须存在，结构体 type 与目标 name 一致。沿当前递归路径检查环，允许多个分支引用同一类型。解析和展开均限制深度、节点数及输出大小，超限报告路径并停止。描述从深度 1 开始，最多 16 层，整份校验最多访问 100000 个描述（含独立定义检查）。Python 另限制展开预算和格式化输出为 16 MiB，超限时可缩小查询范围或用 --raw。

| kind | 附加字段 | 布局如何填写 |
| --- | --- | --- |
| struct | type_ref，指向 types 的键 | 对象，按可读名称局部覆盖 |
| array | element，元素描述 | 有序数组，允许重复 |
| set | element，元素描述 | 数组，按 UE 元素相等规则拒绝重复 |
| map | key 和 value，各为一个描述 | 统一用键值对数组，如 `[{"key":1,"value":0.95}]`，拒绝重复键 |
| class | base_class 为父类路径，allow_abstract 为布尔值 | 蓝图用已有资源别名，原生用 /Script/ 路径，复核父类、抽象限制和循环依赖 |

容器整体替换，省略继承，空数组清空。新元素从元素类型默认值构建。数组保序，Map 按键、Set 按元素的规范化表示稳定排序。容器要求所有必需部分均能完整表达。保留[实例属性的失败处理](WidgetInstanceProperties-Design.md#8-生成回写与失败处理)，包括方案 A 对色表的整份拒绝。类引用不创建实例，P9 的 class_path 不变。

## 3. 名称与默认值

4.1 在收录时调用 GetAuthoredName 取得可读名。4.2 将在预检及回写时基于当前反射定义重新建立双向映射。C++ 成员用声明名，蓝图成员用结构体定义中的用户成员名。禁止截断下划线、依赖本地化显示文本或持久化内部 GUID 名称。编译或重载后重新解析。歧义、删除或重命名导致无法匹配时指出组件及成员路径，拒绝猜测。

公共定义只记录结构。组件顶层复杂属性可用 defaults 保存当前具体组件类的可表达默认值，按布局值格式记录，不能同时填 default_value。遇到依赖布局别名或无法完整表达的值时省略该属性的 defaults，查询结果无该字段，不能推断为空。生成与差异导出以真实组件默认值为准。类型路径用于索引，布局不填 type_ref、defaults 或内部反射名。

ProductInfo 与 Cost 都是结构体，4.1 的 assignable 均为 false，Price、Currency 和 Stock 为 true。KindOf 识别出的特殊结构体仍按原格式处理。其他结构体只在项目定义且有成员、每个成员都可表达时记录完整默认值。只读、隐藏、资源别名或无法表示的嵌套值会使整个顶层 defaults 省略。空容器记录为 []，非空容器不能用空对象替代丢失的值。

采集嵌套的 FSlateBrush 时，先复用布局编码，再用索引读取时的同一套 Brush 规则检查结果。margin 各分量须在 0 到 1 之间，image_size、outline_settings.width 和 corner_radii 不能为负。某个元素越界时，保留类型描述，省略整个顶层属性的 defaults。每次采集该属性只警告首个越界位置，正常的资源别名省略不报警。已有文件包含非法默认值时，读取及合并仍须失败，不能用省略规则修复磁盘数据。

校验器按描述递归检查成员、枚举名、数值范围、十进制字符串 int64、颜色、Brush 和 FText。Map 每项恰有 key 和 value，Map 键和 Set 元素不能重复。默认值从深度 1 开始，最多 16 层，整份索引最多访问 100000 个值，紧凑 JSON 的 UTF-8 合计上限为 16 MiB。错误位置例如 WBP_Card.ProductInfo.defaults.Cost.Price。两端都使用 [Review 样例](../Scripts/Tests/Fixtures/IndexReview.json)。

容器的 C++ 模板参数须与子描述一致，允许 UE 在逗号和模板括号旁输出空格。禁止容器直接包含容器，允许经结构体间接包含。TSubclassOf 的参数须匹配 base_class 的类名及 UE 前缀，allow_abstract 必须是布尔值。4.1 只采集可独立表达的原生类路径。离线检查路径格式和索引内的数据，无法确认类是否存在、是否继承指定基类或是否抽象，也无法执行项目自定义的相等或哈希逻辑。采集时由 UE 核对实际类。

## 4. 升级与保存

1. 新工具按原规则读 v1、v2。只读查询和编辑器启动均不改文件。首次写入新索引使用 v3。已有旧索引在确认重建前继续以 v2 写入可表达数据，v1 首次正常保存仍升级到 v2，提示新能力需重建。无法无损写入时保留原文件并提示重建。旧工具必须拒绝未知版本。
2. 升级时扫描真实资产，预览版本、资产及类型变化。保留描述、复用标记、标签和预览。升级预览若发现无法读取、缺失或范围外资产，先提示处理这些路径。取消、扫描不完整或类型冲突时不发布。确认后复查配置及文件快照，按现有明细发布顺序写入，types 和 assets 在同一个主文件中一起校验、替换。禁止仅改版本号。
3. 增量保存时一并捕获已保存组件的属性、默认值及其引用的全部类型。合并最新索引，同路径同定义只留一份。定义变化时重新核对直接及间接引用它的其他组件，无法从已保存状态一致更新时保留原索引并提示重建。结构体单独变更也需刷新受影响组件或提示重建。文件并发变化后重新合并并校验，不能用旧快照覆盖他人修改。
4. 从所有保留资产出发，沿成员、元素、键和值追踪引用。清理预览列出无人引用的类型，确认后仅删除这些索引定义，不删除资产。路径迁移须同步更新引用。不得发布悬空引用。退出阶段沿用方案 B，只处理已捕获数据，不能安全完成时提示重建，禁止在模块卸载时重新加载资产。

## 5. Python 离线查询

保留原有筛选参数、结果列表及字符串表查询。先检验整份索引，再按资产和顶层属性筛选。针对 v3，默认只在返回副本中为命中资产的结构体描述补充 members，逐层解析容器和嵌套引用，保留 type_ref 和组件各自的 defaults。使用 `--raw` 返回未展开的资产记录。查询不写文件，展开结果不可直接写回索引。旧索引缺少赋值能力时沿用报错及重建提示。

例如用 `--reusable --name WBP_Card --property ProductInfo` 查询示例，应能读取 ProductInfo.members.Cost.members.Price.type 为 float，ProductInfo.defaults.Cost.Price 为 10。4.1 加 --assignable 会得到空列表。缺少 Money 时返回非零退出码，诊断包含资产、属性路径及缺失的类型路径，不能把错误作为空结果返回。
