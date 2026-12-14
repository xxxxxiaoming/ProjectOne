"""Schema v1 boundaries for virtual lists, trees and dynamic boxes."""
import copy
import json
from pathlib import Path

from jsonschema import Draft202012Validator

plugin = Path(__file__).resolve().parents[2]
schema = json.loads((plugin / "Resources/Schemas/layout.schema.json").read_text())
validator = Draft202012Validator(schema)
page = json.loads((plugin / "Examples/p10_views.layout.json").read_text())
validator.validate(page)
panels = {n["type"]: n for n in page["root"]["children"] if "entry_class_path" in n}
assert set(panels) == {"ListView", "TileView", "TreeView", "DynamicEntryBox"}
count = 0
for kind, fixture in panels.items():
    for change in ("missing_class", "child", "wrong_field", "negative_spacing"):
        node = copy.deepcopy(fixture)
        node.pop("slot")
        if change == "missing_class":
            del node["entry_class_path"]
        elif change == "child":
            node["children"] = [{"name": "Row", "type": "Spacer", "is_variable": False}]
        elif change == "wrong_field":
            node["properties"]["items"] = []
        else:
            node["properties"]["entry_spacing"] = [-1, 0]
        assert not validator.is_valid(dict(page, root=node)), (kind, change)
        count += 1
for kind, field, value in [("ListView", "selection_mode", "Toggle"), ("TileView", "entry_height", 0),
                          ("TreeView", "orientation", "Horizontal"), ("DynamicEntryBox", "selection_mode", "None")]:
    node = copy.deepcopy(panels[kind])
    node.pop("slot")
    node["properties"][field] = value
    assert not validator.is_valid(dict(page, root=node)), (kind, field)
    count += 1
print(f"PASS: P10 page and {count} schema rejection cases")
