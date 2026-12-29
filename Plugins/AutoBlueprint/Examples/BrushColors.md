# Agent 编写 Brush 颜色

参照 [原生与组件布局](instance_appearance.layout.json)。原生 brush、按钮 style 各状态和 instance_properties.AmountBrush 使用同一颜色格式。

```json
{
  "tint": [1, 0.5, 0.25, 1],
  "outline_settings": { "color": { "specified": [2, 0, 0, 1] } }
}
```

两处也可直接填字符串 `"Foreground"`、`"SubduedForeground"` 或 `"UseStyle"`。组件仅改宽度写 `{"outline_settings":{"width":3}}`。Brush 仍可赋值。不要生成 `color_table`，也不要根据预览颜色猜测替代值。遇到 UNSUPPORTED_COLOR_TABLE，保留旧文件并让用户指定固定 RGBA。
