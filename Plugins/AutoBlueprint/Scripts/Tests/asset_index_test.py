"""Exercise the public CLI against disposable JSON files, with no UE or LFS."""

import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / "Tools" / "query_asset_index.py"
SOURCE = "Content/UI/Textures/按钮.png"
HASH = "a0" * 16


class QueryTests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.file = Path(tmp.name) / "AssetIndex.json"
        self.assets = {}
        for folder, source in (("UIBackup", "Other/Button.png"), ("UI/B", SOURCE), ("UI/A", SOURCE)):
            path = f"/Game/{folder}/T_Key.T_Key"
            self.assets[path] = dict(name="T_Key", type="Texture2D", object_path=path,
                                     properties=dict(source_file=source, hash_algorithm="MD5",
                                                     source_hash=HASH, width=20, height=10))
        self.root = dict(version=1, assets=self.assets)
        self.save()

    def save(self):
        self.file.write_text(json.dumps(self.root), encoding="utf-8")

    def invoke(self, *args, success=True):
        before = self.file.read_bytes() if self.file.exists() else None
        p = subprocess.run([sys.executable, str(SCRIPT), "--index", str(self.file), *args],
                           cwd=self.file.parent, capture_output=True)
        self.assertEqual(before, self.file.read_bytes() if self.file.exists() else None)
        if not success:
            self.assertNotEqual(p.returncode, 0)
            self.assertTrue(p.stderr)
            self.assertEqual(p.stdout, b"")
            return p.stderr.decode()
        self.assertEqual(p.returncode, 0, p.stderr)
        self.assertEqual(p.stderr, b"")
        self.assertNotIn(b"local_status", p.stdout)
        return json.loads(p.stdout)

    def v3(self):
        self.root = json.loads((Path(__file__).parent / "Fixtures/AssetIndex-v3.json").read_text(encoding="utf-8"))
        self.save()
        return self.root["types"], self.root["assets"]["/Game/UI/WBP_Card.WBP_Card"]["properties"]["exposed_properties"]

    def test_shared_types(self):
        types, fields = self.v3()
        self.assertEqual(self.invoke("--raw"), list(self.root["assets"].values()))
        card, cart = self.invoke()
        product = card["properties"]["exposed_properties"]["ProductInfo"]
        item = cart["properties"]["exposed_properties"]["ItemInfo"]
        self.assertEqual(product["members"], item["members"])
        cost = product["members"]["Cost"]
        self.assertFalse(product["assignable"])
        self.assertFalse(cost["assignable"])
        self.assertTrue(product["members"]["Stock"]["assignable"])
        self.assertTrue(all(cost["members"][key]["assignable"] for key in ("Price", "Currency")))
        self.assertEqual(product["members"]["Cost"]["members"]["Price"]["type"], "float")
        self.assertEqual([p["defaults"]["Cost"]["Price"] for p in (product, item)], [10, 20])
        self.assertEqual(self.invoke("--property", "ProductInfo", "--assignable"), [])
        self.assertNotIn("members", fields["ProductInfo"])
        self.assertEqual(card["properties"]["exposed_properties"]["Variants"]["element"]["members"], item["members"])

    def test_review_cases(self):
        cases = json.loads((Path(__file__).parent / "Fixtures/IndexReview.json").read_text(encoding="utf-8"))
        for case in cases:
            with self.subTest(case=case["name"]):
                _, fields = self.v3()
                fields["Probe"] = case["field"]
                self.save()
                if case["valid"]:
                    card, = self.invoke("--property", "Probe")
                    self.assertEqual(card["properties"]["exposed_properties"]["Probe"], case["field"])
                    continue
                for args in ((), ("--raw",), ("--name", "NoMatch")):
                    error = self.invoke(*args, success=False)
                    self.assertIn("Probe", error)
                    if case["name"].startswith("Brush "):
                        self.assertIn("WBP_Card.Probe.defaults[0]", error)
                    if case["name"] == "Price string":
                        self.assertIn("Probe.defaults.Cost.Price", error)

    def test_indirect_container(self):
        types, fields = self.v3()
        members = types["/Script/ProjectOne.Money"]["members"]
        members["Codes"] = dict(type="TArray<int32>", kind="array", assignable=False,
                                element=dict(type="int32", assignable=True))
        defaults = fields["ProductInfo"]["defaults"]
        defaults["Cost"]["Codes"] = [1, 2]
        fields["Variants"]["defaults"] = [defaults]
        cart = self.root["assets"]["/Game/UI/WBP_CartItem.WBP_CartItem"]
        cart["properties"]["exposed_properties"]["ItemInfo"]["defaults"]["Cost"]["Codes"] = []
        self.save()
        self.invoke("--raw")
        defaults["Cost"]["Codes"] = [1] * 100001
        self.save()
        self.invoke("--raw", success=False)
        defaults["Cost"]["Codes"] = []
        defaults["Cost"]["Currency"] = "x" * (16 * 1024 * 1024)
        self.save()
        self.invoke("--raw", success=False)

    def test_nested_descriptors(self):
        types, fields = self.v3()
        child = fields["Variants"]["element"]
        fields["Map"] = dict(type="TMap<int32,FProductInfo>", kind="map", key=dict(type="int32", assignable=True),
                             value=child, declaring_class="Example", assignable=False)
        fields["Set"] = dict(type="TSet<int32>", kind="set", element=fields["Map"]["key"],
                             declaring_class="Example", assignable=False)
        fields["Popup"] = dict(type="TSubclassOf<UUserWidget>", kind="class", base_class="/Script/UMG.UserWidget",
                               allow_abstract=False, declaring_class="Example", assignable=False)
        self.save()
        entry, = self.invoke("--property", "Map")
        self.assertIn("Stock", entry["properties"]["exposed_properties"]["Map"]["value"]["members"])
        fields["Popup"]["allow_abstract"] = 1
        self.save()
        self.invoke(success=False)

    def test_invalid_graph_before_filter(self):
        for case in ("cycle", "missing", "unknown", "ambiguous", "type", "extra", "legacy", "defaults", "bad_member", "container", "deep"):
            with self.subTest(case=case):
                types, fields = self.v3()
                cost = types["/Script/ProjectOne.ProductInfo"]["members"]["Cost"]
                if case == "cycle":
                    types["/Script/ProjectOne.Money"]["members"]["Loop"] = cost
                elif case == "missing":
                    del types["/Script/ProjectOne.Money"]
                elif case == "unknown":
                    fields["ProductInfo"]["reflection_name"] = "Price_GUID"
                elif case == "ambiguous":
                    fields["productinfo"] = fields["ProductInfo"]
                elif case == "type":
                    cost["type"] = "Wrong"
                elif case == "extra":
                    fields["Variants"]["element"]["base_class"] = "Wrong"
                elif case == "legacy":
                    self.root["version"] = 2
                    del self.root["types"]
                elif case == "bad_member":
                    fields["ProductInfo"]["defaults"]["Missing"] = 1
                elif case == "container":
                    fields["Variants"]["defaults"] = {}
                elif case == "defaults":
                    fields["ProductInfo"]["default_value"] = "invalid"
                else:
                    for _ in range(17):
                        fields["Variants"]["element"] = dict(type="Array", kind="array", assignable=False,
                                                              element=fields["Variants"]["element"])
                self.save()
                self.invoke("--raw", "--name", "NoMatch", success=False)

    def test_candidates(self):
        all_entries = [self.assets[key] for key in sorted(self.assets)]
        self.assertEqual(self.invoke("--name", "T_Key", "--type", "Texture2D"), all_entries)
        self.assertEqual(self.invoke("--hash", HASH.upper()), all_entries)
        self.assertEqual(self.invoke("--directory", "/Game/UI"), all_entries[:2])
        self.assertEqual(self.invoke("--source", SOURCE), all_entries[:2])
        self.assertEqual(self.invoke("--source", SOURCE, "--directory", "/Game/UI/B/"), all_entries[1:2])
        self.assertEqual(self.invoke("--object-path", all_entries[0]["object_path"]), all_entries[:1])
        self.assertEqual(self.invoke("--source", "Other/按钮.png"), [])

    def widget(self, folder, reusable):
        path = f"/Game/UI/{folder}/WBP_Key.WBP_Key"
        props = dict(class_path=path + "_C", description="确认 Button", tags=["Button", "Confirm"])
        if reusable:
            props.update(named_slots=["Caption"], design_size=dict(width=64, height=32),
                         preview_file=f"UIBlueprintResources/Previews/UI/{folder}/WBP_Key.png",
                         exposed_properties={"Label": dict(type="FText", declaring_class=path + "_C",
                                                           default_value="OK")})
        entry = dict(name="WBP_Key", type="WidgetBlueprint", object_path=path,
                     is_reusable=reusable, properties=props)
        self.assets[path] = entry
        return entry

    def test_components(self):
        first = self.widget("A", True)
        second = self.widget("B", True)
        third = self.widget("C", False)
        self.save()
        self.assertEqual(self.invoke("--type", "WidgetBlueprint"), [first, second, third])
        self.assertEqual(self.invoke("--reusable", "--tag", "Button", "--tag", "Confirm",
                                     "--description", "确认 button", "--property", "Label"), [first, second])
        self.assertEqual(self.invoke("--not-reusable"), [third])
        self.assertEqual(self.invoke("--tag", "Button", "--tag", "Unknown"), [])
        self.assertEqual(self.invoke("--directory", "/Game/UI/B", "--property", "Label"), [second])
        self.assertEqual(self.invoke("--name", "WBP_Key", "--source", SOURCE), [])
        self.assertEqual(len(self.invoke("--hash", HASH)), 3)

    def test_property_capabilities(self):
        self.root["version"] = 2
        item = self.widget("A", True)
        field = item["properties"]["exposed_properties"]["Label"]
        self.save()
        args = ("--reusable", "--property", "Label", "--assignable")
        self.invoke(*args, success=False)
        field["assignable"] = False
        self.save()
        self.assertEqual(self.invoke(*args), [])
        field.update(type="EStyle", assignable=True, enum_values=[dict(name="OK", display_name="确认")])
        self.save()
        self.assertEqual(self.invoke(*args), [item])
        for key, value in (("assignable", "true"), ("enum_values", [{}]), ("enum_values", [1])):
            old = field[key]
            field[key] = value
            self.save()
            self.invoke(*args, success=False)
            field[key] = old

    def test_invalid_components(self):
        for key, invalid in (("tags", [1]), ("class_path", "/Game/W.W"), ("description", None),
                             ("named_slots", {}), ("preview_file", "../Other.png"),
                             ("design_size", {"width": True, "height": 2}),
                             ("exposed_properties", {"Label": {"type": "FText"}})):
            self.widget("A", True)["properties"][key] = invalid
            self.save()
            self.invoke("--type", "Texture2D", success=False)
        self.widget("A", True)["is_reusable"] = "true"
        self.save()
        self.invoke(success=False)

    def add_resource(self, folder, name, kind, **props):
        self.root["version"] = 2
        path = f"/Game/UI/{folder}/{name}.{name}"
        entry = dict(name=name, object_path=path, type=kind, properties=props)
        self.assets[path] = entry
        self.save()
        return entry

    def table(self, folder):
        relative = f"StringTables/UI/{folder}/ST_UI.json"
        entry = self.add_resource(folder, "ST_UI", "StringTable", namespace="UI",
                                  entries_file="UIBlueprintResources/" + relative)
        file = self.file.parent / relative
        file.parent.mkdir(parents=True)
        table = dict(version=1, object_path=entry["object_path"],
                     entries={"Confirm": "确认", "Accept": "确认", "confirm": "接受"})
        file.write_text(json.dumps(table, ensure_ascii=False), encoding="utf-8")
        return file, table

    def test_v2_materials(self):
        parent = self.add_resource("A", "M_Base", "Material", material_domain="UI")
        child = self.add_resource("A", "MI_Test", "MaterialInstanceConstant",
                                  material_domain="UI", parent=parent["object_path"])
        surface = self.add_resource("B", "M_Surface", "Material", material_domain="Surface")
        self.assertEqual(self.invoke("--material-domain", "UI"), [child, parent])
        self.assertEqual(self.invoke("--material-domain", "Surface"), [surface])
        self.assertEqual(len(self.invoke("--type", "Texture2D")), 3)
        self.assertEqual(self.invoke("--type", "MaterialInstanceConstant"), [child])
        child["properties"].pop("parent")
        self.save()
        self.invoke(success=False)

    def test_tables(self):
        first, a = self.table("A")
        second, b = self.table("B")
        before = first.read_bytes()
        self.assertEqual(len(self.invoke("--type", "StringTable")), 2)
        self.assertEqual(self.invoke("--text", "确认"),
                         [dict(object_path=table["object_path"], key=key, text="确认")
                          for table in (a, b) for key in ("Accept", "Confirm")])
        self.assertEqual(len(self.invoke("--key", "Confirm", "--directory", "/Game/UI/A")), 1)
        self.assertEqual(self.invoke("--key", "confirm", "--text", "确认"), [])
        self.assertEqual(self.invoke("--text", "确"), [])
        self.assertEqual(first.read_bytes(), before)
        second.unlink()
        self.invoke("--text", "确认", success=False)
        self.assertEqual(len(self.invoke("--object-path", a["object_path"], "--key", "Confirm")), 1)
        self.assertEqual(len(self.invoke("--hash", HASH)), 3)

    def test_table_integrity(self):
        file, table = self.table("A")
        for data in (b"{", b'{"entries":{},"entries":{}}', b"\xff",
                     json.dumps(dict(table, object_path="/Game/UI/ST.ST")).encode(),
                     json.dumps(dict(table, entries={"Confirm": 1})).encode(),
                     json.dumps(dict(table, version=2)).encode()):
            file.write_bytes(data)
            self.invoke("--key", "Confirm", success=False)
        self.assets[table["object_path"]]["properties"]["entries_file"] = "../outside.json"
        self.save()
        self.invoke(success=False)

    def test_old_version_rejects_new_kinds(self):
        self.table("A")
        self.root["version"] = 1
        self.save()
        self.invoke(success=False)

    def test_external_table_link(self):
        file, table = self.table("A")
        outside = self.file.parent / "other.json"
        file.rename(outside)
        try:
            file.symlink_to(outside)
        except OSError:
            self.skipTest("symlink creation not permitted")
        self.invoke("--text", "确认", success=False)

    def test_standalone_script(self):
        copy = self.file.parent / SCRIPT.name
        copy.write_bytes(SCRIPT.read_bytes())
        data = subprocess.check_output([sys.executable, str(copy), "--index", self.file.name],
                                       cwd=self.file.parent)
        self.assertEqual(json.loads(data), self.invoke())

    def test_optional_fields(self):
        for entry in self.assets.values():
            entry["properties"] = {}
        self.save()
        self.assertEqual(len(self.invoke()), 3)
        self.assertEqual(self.invoke("--hash", HASH), [])

    def test_invalid_input(self):
        for key, value in (("--source", "../A.png"), ("--source", "X:/A.png"),
                           ("--directory", "/Engine"), ("--hash", "not-md5"), ("--object-path", "/Game/UI")):
            self.invoke(key, value, success=False)
        self.file.unlink()
        self.invoke(success=False)

    def test_invalid_index(self):
        for raw in (b"{}", b"[", b"\xff", b'{"version":3,"assets":{}}',
                    b'{"version":1,"version":1,"assets":{}}', b'{"version":true,"assets":{}}'):
            self.file.write_bytes(raw)
            self.invoke(success=False)
        entry = next(iter(self.assets.values()))
        for key, value in (("object_path", "/Game/X.X"), ("name", "Other"), ("properties", None),
                           ("properties", {"source_file": "/secret"}), ("properties", {"source_hash": HASH}),
                           ("properties", {"width": 0, "height": 1}), ("properties", {"local_status": "ok"})):
            previous = entry[key]
            entry[key] = value
            self.save()
            self.invoke("--name", "unrelated", success=False)
            entry[key] = previous


if __name__ == "__main__":
    unittest.main()
