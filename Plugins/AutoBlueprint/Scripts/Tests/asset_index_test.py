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
            return
        self.assertEqual(p.returncode, 0, p.stderr)
        self.assertEqual(p.stderr, b"")
        self.assertNotIn(b"local_status", p.stdout)
        return json.loads(p.stdout)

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
        for raw in (b"{}", b"[", b"\xff", b'{"version":2,"assets":{}}',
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
