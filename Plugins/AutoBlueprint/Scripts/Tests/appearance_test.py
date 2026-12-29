"""Exercise the native and component protocol. UE tests cover actual asset and field types."""
import json
from pathlib import Path

from jsonschema import Draft202012Validator

plugin = Path(__file__).resolve().parents[2]
schema = json.loads((plugin / "Resources/Schemas/layout.schema.json").read_text())
page = json.loads((plugin / "Examples/instance_appearance.layout.json").read_text())
validator = Draft202012Validator(schema)
validator.validate(page)
nodes = page["root"]["children"]
image, prompt, label, component = nodes
assert image["properties"]["brush"]["resource"] == component["instance_properties"]["AmountBrush"]["resource"]
assert label["properties"]["text"] == component["instance_properties"]["AmountTitle"]

def check(node, value, valid=True):
    root = {k: v for k, v in node.items() if k != "slot"}
    if node is component:
        root["instance_properties"] = {"Override": value}
    else:
        root["properties"] = {"brush" if node is image else "text": value}
    assert validator.is_valid(dict(page, root=root)) == valid, (root, valid)

for node in (image, component):
    for draw in ("NoDrawType", "Image", "Box", "Border", "RoundedBox"):
        check(node, {"draw_as": draw, "resource": None})
    for color in ("Foreground", "SubduedForeground", "UseStyle",
                  [1, 1, 0, 0], {"specified": [2, -1, 0, 1]}):
        check(node, {"tint": color, "outline_settings": {"color": color}})
    for name in ("Panel", "Unknown"):
        check(node, {"tint": {"color_table": name}}, False)
        check(node, {"outline_settings": {"color": {"color_table": name}}}, False)
    for brush in ({"image_size": [-1, 20]}, {"image_size": [2]}, {"draw_as": "Round"},
                  {"tint": [2, 1, 0, 0]}, {"margin": [0, 1, 2, 3]}, {"tiling": "NoMirror"},
                  {"mirroring": "NoTile"}, {"resource": "bad path"}, {"outline_settings": {"width": -2}},
                  {"outline_settings": {"color": "unknown"}}, {"outline_settings": {"corner_radii": [1]}},
                  {"outline_settings": {"use_brush_transparency": 1}}, {"outline_settings": {"oops": 2}}):
        check(node, brush, False)

for node in (prompt, component):
    for value in ("", "U_本班得分", {"namespace": "", "key": "A", "source": "确定"},
                  {"string_table": "labels", "key": "Confirm"}):
        check(node, value)
    for bad in ({"key": "A"}, {"string_table": "labels", "key": ""}, {"namespace": "Shop", "key": "A"},
                {"namespace": "", "key": "A", "source": "Hmm", "string_table": "labels"}):
        check(node, bad, False)
print("PASS: native and component Brush / FText schema, example and rejection cases")
