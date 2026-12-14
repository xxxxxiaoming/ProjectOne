"""Check P8 fixture coverage and schema boundaries without starting Unreal Editor."""
import json
from pathlib import Path

from jsonschema import Draft202012Validator


plugin = Path(__file__).resolve().parents[2]
schema = json.loads((plugin / "Resources/Schemas/layout.schema.json").read_text())
fixture = json.loads((plugin / "Examples/p8_panels.layout.json").read_text())
validator = Draft202012Validator(schema)
validator.validate(fixture)

slots = {
    "ScrollBox": "ScrollBox",
    "WrapBox": "WrapBox",
    "GridPanel": "Grid",
    "UniformGridPanel": "UniformGrid",
    "StackBox": "StackBox",
    "WidgetSwitcher": "WidgetSwitcher",
    "SafeZone": "SafeZone",
}
panels = fixture["root"]["children"]
assert {panel["type"] for panel in panels} == set(slots)
for panel in panels:
    assert panel["slot"]["type"] == "Canvas"
    assert panel["children"]
    assert all(child["slot"]["type"] == slots[panel["type"]] for child in panel["children"])

# Validate each attribute in the same node/slot definition used by the full schema.
cases = [
    ("nodeScrollBox", "orientation", "Horizontal", "Diagonal"),
    ("nodeScrollBox", "scrollbar_visibility", "Collapsed", "Auto"),
    ("nodeWrapBox", "wrap_size", 1, 0),
    ("nodeWrapBox", "inner_slot_padding", [2, 3], [2, -1]),
    ("slotGrid", "row", 0, -1),
    ("slotGrid", "column", 2, 2.5),
    ("slotGrid", "row_span", 2, 0),
    ("slotGrid", "column_span", 1024, 1025),
    ("nodeUniformGridPanel", "min_slot_width", 0, -1),
    ("nodeUniformGridPanel", "slot_padding", [1, 2, 3, 4], [1, 2]),
    ("slotUniformGrid", "column", 1023, 1024),
    ("nodeStackBox", "orientation", "Vertical", "Left"),
    ("slotStackBox", "fill", 2, 0),
    ("nodeWidgetSwitcher", "active_index", 0, -1),
    ("nodeSafeZone", "pad_bottom", False, 1),
]
for definition, field, valid, invalid in cases:
    properties = schema["$defs"][definition]["properties"]
    if definition.startswith("node"):
        properties = properties["properties"]["properties"]
    rule = Draft202012Validator(properties[field])
    assert rule.is_valid(valid) and not rule.is_valid(invalid), (definition, field)

assert "padding" not in schema["$defs"]["slotUniformGrid"]["properties"]
assert "default" not in schema["$defs"]["nodeWidgetSwitcher"]["properties"]["properties"]["properties"]["active_index"]
print(f"PASS: seven P8 panels and their child slots, {len(cases)} valid/invalid field pairs")
