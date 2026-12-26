"""Structural checks only. UE reflection validates each actual component field."""
import json
from pathlib import Path

from jsonschema import Draft202012Validator

plugin = Path(__file__).resolve().parents[2]
schema = json.loads((plugin / "Resources/Schemas/layout.schema.json").read_text())
page = json.loads((plugin / "Examples/instance_amounts.layout.json").read_text())
Draft202012Validator(schema).validate(page)
nodes = page["root"]["children"]
assert [n.get("instance_properties", {}).get("Amount", 1) for n in nodes] == [1, 5, 10]
defs = schema["$defs"]
rule = defs["nodeUserWidget"]["properties"]["instance_properties"]
check = Draft202012Validator({"$defs": defs, **rule})
check.validate({})
check.validate(dict(Amount=1, Enabled=True, Id="9223372036854775807", Mode="NewEnumerator1",
                    Icon=None, Paint={"resource": "mat"}, Offset=[1, 2], Tint=[1, 0, 0, 1]))
for bad in (None, [], 1, {"A": []}, {"A": [1, False]}, {"A": {"object_path": "/Game/T.T"}},
            {"A": {"resource": ""}}, {"A": {"resource": "a", "extra": 1}}, {"A": {"value": 2}}):
    assert not check.is_valid(bad), bad
for name, definition in defs.items():
    if name.startswith("node") and name != "nodeUserWidget":
        assert "instance_properties" not in definition.get("properties", {})
print("PASS: instance property schema and three-button fixture")
