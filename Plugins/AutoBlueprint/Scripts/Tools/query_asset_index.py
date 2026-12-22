"""Read the committed AutoBlueprint asset index without loading UE assets."""

import argparse
import json
from pathlib import Path
import re
import sys


# Also allow copying just the script and passing --index on a machine without the project.
PROJECT = (Path(__file__).resolve().parent / "../../../..").resolve()
DEFAULT_INDEX = PROJECT / "UIBlueprintResources" / "AssetIndex.json"
MD5 = re.compile(r"[0-9a-fA-F]{32}")
FIELDS = {"source_file", "source_hash", "hash_algorithm", "width", "height"}


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate key: {key}")
        result[key] = value
    return result


def relative_path(value):
    if not isinstance(value, str) or ":" in value or "\\" in value or any(
        part in ("", ".", "..") for part in value.split("/")
    ):
        raise ValueError(f"invalid project-relative path: {value!r}")
    return value


def directory(value):
    path = value[:-1] if value.endswith("/") else value
    if not (path + "/").startswith("/Game/") or "." in path:
        raise ValueError(f"invalid package directory: {value}")
    relative_path(path[1:])
    return path + "/"


def object_path(value):
    package, dot, name = value.partition(".")
    folder, _, leaf = package.rpartition("/")
    if not dot or not name or not leaf or "//" in value or re.search(r'[./\\:\s]', name + leaf):
        raise ValueError(f"invalid object path: {value}")
    directory(folder)
    return value


def digest(value):
    if not isinstance(value, str) or not MD5.fullmatch(value):
        raise ValueError(f"invalid MD5: {value!r}")
    return value.lower()


def validate_widget(path, entry):
    props = entry["properties"]
    allowed = {"class_path", "description", "tags", "named_slots", "design_size",
               "preview_file", "exposed_properties"}
    if (type(entry["is_reusable"]) is not bool or not isinstance(props, dict)
            or not props.keys() <= allowed or props.get("class_path") != path + "_C"
            or not isinstance(props.get("description", ""), str)):
        raise ValueError(f"invalid widget properties: {path}")
    for key in ("tags", "named_slots"):
        values = props.get(key, [])
        if not isinstance(values, list) or not all(isinstance(x, str) for x in values):
            raise ValueError(f"invalid {key}: {path}")
    if "preview_file" in props:
        expected = "UIBlueprintResources/Previews/" + path[6:].partition(".")[0] + ".png"
        if not entry["is_reusable"] or props["preview_file"] != expected:
            raise ValueError(f"invalid preview: {path}")
    if "design_size" in props:
        size = props["design_size"]
        if (not isinstance(size, dict) or set(size) != {"width", "height"}
                or not all(type(n) in (int, float) and 0 < n <= 16384 for n in size.values())):
            raise ValueError(f"invalid design size: {path}")
    fields = props.get("exposed_properties", {})
    if not isinstance(fields, dict):
        raise ValueError(f"invalid exposed properties: {path}")
    for name, field in fields.items():
        if (not name or not isinstance(field, dict)
                or not {"type", "declaring_class"} <= field.keys()
                or not field.keys() <= {"type", "declaring_class", "category", "tooltip", "default_value",
                                        "assignable", "enum_values"}
                or not isinstance(field.get("assignable", False), bool)
                or not all(isinstance(field[k], str) for k in field.keys() - {"assignable", "enum_values"})):
            raise ValueError(f"invalid property {name}: {path}")
        if "enum_values" in field:
            choices = field["enum_values"]
            if not field.get("assignable") or not isinstance(choices, list):
                raise ValueError(f"invalid enum {name}: {path}")
            seen = set()
            for item in choices:
                if (not isinstance(item, dict) or set(item) != {"name", "display_name"}
                        or not all(isinstance(s, str) for s in item.values())
                        or not item["name"] or item["name"].casefold() in seen):
                    raise ValueError(f"invalid enum value {name}: {path}")
                seen.add(item["name"].casefold())


DOMAINS = ("Surface", "DeferredDecal", "LightFunction", "Volume", "PostProcess", "UI", "RuntimeVirtualTexture")


def validate_resource(path, kind, props):
    if not isinstance(props, dict):
        raise ValueError(f"invalid properties: {path}")
    if kind == "StringTable":
        expected = "UIBlueprintResources/StringTables/" + path[6:].partition(".")[0] + ".json"
        if (set(props) != {"namespace", "entries_file"} or not isinstance(props["namespace"], str)
                or path.partition(".")[0].rsplit("/", 1)[-1] != path.partition(".")[2]
                or props["entries_file"] != expected):
            raise ValueError(f"invalid table metadata: {path}")
        return
    keys = {"material_domain"}
    if kind == "MaterialInstanceConstant":
        keys.add("parent")
        parent = props.get("parent")
        if not isinstance(parent, str) or not re.fullmatch(r"/[^./\\:\s]+(?:/[^./\\:\s]+)+\.[^./\\:\s]+", parent):
            raise ValueError(f"invalid material parent: {path}")
    if set(props) != keys or props["material_domain"] not in DOMAINS:
        raise ValueError(f"invalid material metadata: {path}")


def matching_entries(args, entry):
    # Resolve only the verified package-derived suffix relative to the supplied index.
    root = args.index.resolve().parent
    suffix = entry["properties"]["entries_file"].split("/", 1)[1]
    file = root / suffix
    if file.resolve() != file:
        raise ValueError(f"unexpected table location: {file}")
    try:
        table = json.loads(file.read_text(encoding="utf-8"), object_pairs_hook=unique_object)
    except (ValueError, RecursionError) as exc:
        raise ValueError(f"{file}: {exc}") from exc
    if (not isinstance(table, dict) or set(table) != {"version", "object_path", "entries"}
            or type(table["version"]) is not int or table["version"] != 1
            or table["object_path"] != entry["object_path"] or not isinstance(table["entries"], dict)):
        raise ValueError(f"invalid table or asset identity: {file}")
    for key, text in sorted(table["entries"].items()):
        if not key or not isinstance(text, str):
            raise ValueError(f"invalid entry: {file}")
        if (args.key is None or args.key == key) and (args.text is None or args.text == text):
            yield dict(object_path=entry["object_path"], key=key, text=text)


def validate_entry(path, entry, version):
    types = ("Texture2D", "WidgetBlueprint")
    if version == 2:
        types += ("Material", "MaterialInstanceConstant", "StringTable")
    object_path(path)
    keys = {"name", "object_path", "type", "properties"}
    if isinstance(entry, dict) and entry.get("type") == "WidgetBlueprint":
        keys.add("is_reusable")
    if not isinstance(entry, dict) or set(entry) != keys:
        raise ValueError(f"invalid asset fields: {path}")
    if (entry["object_path"] != path or entry["name"] != path.split(".")[1]
            or entry["type"] not in types):
        raise ValueError(f"inconsistent or unsupported asset: {path}")

    if entry["type"] in ("StringTable", "Material", "MaterialInstanceConstant"):
        validate_resource(path, entry["type"], entry["properties"])
        return
    if entry["type"] == "WidgetBlueprint":
        validate_widget(path, entry)
        return

    props = entry["properties"]
    if not isinstance(props, dict) or not props.keys() <= FIELDS:
        raise ValueError(f"invalid properties: {path}")
    if "source_file" in props:
        relative_path(props["source_file"])
    if "source_hash" in props or "hash_algorithm" in props:
        if props.get("hash_algorithm") != "MD5":
            raise ValueError(f"expected MD5: {path}")
        digest(props.get("source_hash"))
    if "width" in props or "height" in props:
        for side in ("width", "height"):
            n = props.get(side)
            if type(n) is not int or not 0 < n <= 2147483647:
                raise ValueError(f"invalid {side}: {path}")


def query(args):
    root = json.loads(args.index.read_text(encoding="utf-8"), object_pairs_hook=unique_object)
    if (not isinstance(root, dict) or set(root) != {"version", "assets"}
            or type(root["version"]) is not int or root["version"] not in (1, 2)
            or not isinstance(root["assets"], dict)):
        raise ValueError("invalid index or unsupported version")

    result = []
    seen = set()
    for path, entry in sorted(root["assets"].items()):
        if path.lower() in seen:
            raise ValueError(f"duplicate UE object path: {path}")
        seen.add(path.lower())
        validate_entry(path, entry, root["version"])
        props = entry["properties"]
        if (args.name is not None and entry["name"] != args.name
                or args.type is not None and entry["type"] != args.type
                or args.object_path is not None and path != args.object_path
                or args.directory is not None and not path.startswith(args.directory)
                or args.reusable is not None and entry.get("is_reusable") is not args.reusable
                or any(tag not in props.get("tags", []) for tag in args.tag)
                or args.description is not None and ("description" not in props
                    or args.description.casefold() not in props["description"].casefold())
                or args.property is not None and args.property not in props.get("exposed_properties", {})
                or args.material_domain is not None and props.get("material_domain") != args.material_domain
                or args.source is not None and props.get("source_file") != args.source
                or args.hash is not None and props.get("source_hash", "").lower() != args.hash):
            continue
        if args.assignable:
            field = props["exposed_properties"][args.property]
            if "assignable" not in field:
                raise ValueError(f"{path}.{args.property}: rebuild the index or save the widget to refresh capabilities")
            if not field["assignable"]:
                continue
        if args.key is not None or args.text is not None:
            if entry["type"] == "StringTable":
                result.extend(matching_entries(args, entry))
        else:
            result.append(entry)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--index", type=Path, default=DEFAULT_INDEX)
    parser.add_argument("--name")
    parser.add_argument("--type")
    parser.add_argument("--object-path", type=object_path)
    parser.add_argument("--directory", type=directory)
    parser.add_argument("--source", type=relative_path)
    parser.add_argument("--hash", type=digest, help="historical source MD5")
    reuse = parser.add_mutually_exclusive_group()
    reuse.add_argument("--reusable", action="store_true", default=None)
    reuse.add_argument("--not-reusable", action="store_false", dest="reusable")
    parser.add_argument("--tag", action="append", default=[], help="require each exact tag")
    parser.add_argument("--description", help="case-insensitive substring")
    parser.add_argument("--property", help="exact exposed property name")
    parser.add_argument("--material-domain", choices=DOMAINS)
    parser.add_argument("--key", help="exact string table key")
    parser.add_argument("--text", help="exact source text across string tables")
    parser.add_argument("--assignable", action="store_true", help="require an assignable --property")
    args = parser.parse_args()
    if args.assignable and not args.property:
        parser.error("--assignable requires --property")
    try:
        data = json.dumps(query(args), ensure_ascii=False, indent=2, sort_keys=True)
        sys.stdout.buffer.write((data + "\n").encode("utf-8"))
    except (OSError, ValueError, RecursionError, RuntimeError) as exc:
        parser.exit(1, f"{args.index}: {exc}\n")


if __name__ == "__main__":
    main()
