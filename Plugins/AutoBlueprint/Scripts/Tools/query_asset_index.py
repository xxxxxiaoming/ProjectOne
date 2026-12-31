"""Read the committed AutoBlueprint asset index without loading UE assets."""

import argparse
import json
from pathlib import Path
import re
import struct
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


def validate_widget(path, entry, graph):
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
    if graph:
        graph.names(fields, path)
        for name, field in fields.items():
            graph.visit(field, f"{path}.{name}")
    else:
        validate_fields(fields, path)


def validate_fields(fields, path):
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


TYPE_PATH = re.compile(r"/(?:Script/|Game/(?:[\w-]+/)*?)[\w-]+\.[\w-]+")
CHILDREN = {"array": ("element",), "set": ("element",), "map": ("key", "value")}
EXTRA = {**CHILDREN, "struct": ("type_ref",), "class": ("base_class", "allow_abstract")}


MAX_FLOAT = 3.4028234663852886e38
FIXED = {"FColor": 4, "FLinearColor": 4, "FMargin": 4, "FVector2D": 2}
CONTAINERS = {"array": "TArray", "set": "TSet", "map": "TMap"}
ASSET_NAMES = ("UTexture", "UTexture2D", "UMaterial", "UMaterialInterface", "UMaterialInstance", "UMaterialInstanceConstant")
BRUSH_MODES = {
    "draw_as": ("NoDrawType", "Image", "Box", "Border", "RoundedBox"),
    "tiling": ("NoTile", "Horizontal", "Vertical", "Both"),
    "mirroring": ("NoMirror", "Horizontal", "Vertical", "Both"),
    "rounding_type": ("FixedRadius", "HalfHeightRadius"),
}


def compact_type(name):
    # UE adds spaces before closing nested template brackets and after TSubclassOf.
    return re.sub(r"\s+", "", name)


def asset_type(cpp):
    return any(cpp in (name + "*", f"TObjectPtr<{name}>") for name in ASSET_NAMES)


def check_shape(field, path):
    kind = field.get("kind")
    cpp = compact_type(field["type"])
    if not cpp:
        raise ValueError(f"{path}: empty type")
    if kind and field["assignable"]:
        raise ValueError(f"{path}: complex assignment not supported in 4.1")
    if kind in CONTAINERS:
        children = [field[key] for key in CHILDREN[kind]]
        if any(not isinstance(c, dict) or not isinstance(c.get("type"), str)
               or c.get("kind") in tuple(CONTAINERS) for c in children):
            raise ValueError(f"{path}: invalid or directly nested container")
        expected = CONTAINERS[kind] + "<" + ",".join(compact_type(c["type"]) for c in children) + ">"
        if cpp != expected:
            raise ValueError(f"{path}: expected {expected}, received {cpp}")
    elif kind == "class":
        base = field["base_class"]
        if not isinstance(base, str) or len(base) >= 1024 or not TYPE_PATH.fullmatch(base):
            raise ValueError(f"{path}: invalid base_class")
        name = base.rsplit(".", 1)[1]
        if cpp not in {f"TSubclassOf<{prefix}{name}>" for prefix in ("U", "A", "I")}:
            raise ValueError(f"{path}: class does not match {base}")
    elif kind == "struct":
        if cpp in (*FIXED, "FSlateBrush", "FText", "FName", "FString") or not cpp.startswith("F"):
            raise ValueError(f"{path}: invalid struct type {cpp}")
    elif cpp.startswith(("TMap<", "TSet<", "TArray<", "TSubclassOf<")):
        raise ValueError(f"{path}: missing complex type description")
    elif (field["assignable"] and "enum_values" not in field and not asset_type(cpp)
          and cpp not in (*FIXED, "FSlateBrush", "FText", "FName", "FString", "int32", "int64", "float", "double", "bool")):
        raise ValueError(f"{path}: unsupported assignment to {cpp}")
    if "enum_values" in field and ("*" in cpp or cpp.startswith("TObjectPtr<") or not field["enum_values"]
                                   or cpp in (*FIXED, "bool", "int32", "int64", "float", "double",
                                              "FText", "FName", "FString", "FSlateBrush")):
        raise ValueError(f"{path}: incompatible enum_values")


def number(value, low=-MAX_FLOAT, high=MAX_FLOAT):
    return type(value) in (int, float) and low <= value <= high


def vector(value, length, low=-MAX_FLOAT, high=MAX_FLOAT):
    return isinstance(value, list) and len(value) == length and all(number(v, low, high) for v in value)


def valid_brush(value, outline=False):
    if not isinstance(value, dict) or not value:
        return False
    for name, part in value.items():
        if name in BRUSH_MODES and outline == (name == "rounding_type"):
            valid = part in BRUSH_MODES[name]
        elif name == ("color" if outline else "tint"):
            valid = (part in ("UseStyle", "Foreground", "SubduedForeground") or vector(part, 4, 0, 1)
                     or isinstance(part, dict) and set(part) == {"specified"} and vector(part["specified"], 4))
        elif outline:
            valid = (name == "corner_radii" and vector(part, 4, 0)
                     or name == "width" and number(part, 0)
                     or name == "use_brush_transparency" and type(part) is bool)
        else:
            valid = (name == "resource" and part is None
                     or name == "image_size" and vector(part, 2, 0)
                     or name == "margin" and vector(part, 4, 0, 1)
                     or name == "outline_settings" and valid_brush(part, True))
        if not valid:
            return False
    return True


def scalar_default(field, value, path):
    cpp = compact_type(field["type"])
    text = isinstance(value, str)
    if "enum_values" in field:
        valid = any(value == choice["name"] for choice in field["enum_values"])
    elif cpp == "bool":
        valid = type(value) is bool
    elif cpp == "int32":
        valid = number(value, -(2**31), 2**31 - 1) and int(value) == value
    elif cpp == "int64":
        if text and re.fullmatch(r"-?[0-9]+", value):
            digits = value.lstrip("-").lstrip("0") or "0"
            if len(digits) <= 19:
                parsed = -int(digits) if value.startswith("-") else int(digits)
                if -(2**63) <= parsed < 2**63:
                    return parsed
        valid = False
    elif cpp in ("float", "double"):
        limit = MAX_FLOAT if cpp == "float" else sys.float_info.max
        valid = number(value, -limit, limit)
        if valid and cpp == "float":
            return struct.unpack("f", struct.pack("f", value))[0]
    elif cpp in ("FString", "FName"):
        valid = text and (cpp != "FName" or len(value.encode("utf-16-le")) < 2048)
        if valid and cpp == "FName":
            return value.casefold()
    elif cpp in FIXED:
        limit = sys.float_info.max if cpp == "FVector2D" else MAX_FLOAT
        valid = vector(value, FIXED[cpp], -limit, limit)
        if valid and cpp == "FColor":
            valid = all(0 <= v <= 255 and int(v) == v for v in value)
        if valid:
            return tuple(value)
    elif cpp == "FText":
        valid = text or (isinstance(value, dict) and set(value) == {"namespace", "key", "source"}
                         and all(isinstance(v, str) for v in value.values()) and value["key"])
    elif cpp == "FSlateBrush":
        valid = valid_brush(value)
    else:
        valid = value is None and asset_type(cpp)
    if not valid:
        raise ValueError(f"{path}: expected {cpp}, received {type(value).__name__} ({str(value)[:64]})")
    return value if not isinstance(value, (list, dict)) else json.dumps(value, sort_keys=True)


class TypeGraph:
    """Check every edge, even when filters or --raw hide the offending widget."""

    def __init__(self, types):
        if not isinstance(types, dict):
            raise ValueError("invalid types")
        self.types = types
        self.values_left = 100_000
        self.default_bytes = 16 * 1024 * 1024
        self.remaining = 100_000
        self.bytes_left = 16 * 1024 * 1024
        self.names(types, "types")
        for path, item in types.items():
            if (len(path) >= 1024 or not TYPE_PATH.fullmatch(path) or not isinstance(item, dict)
                    or set(item) != {"name", "kind", "members"} or item["kind"] != "struct"
                    or item["name"] != "F" + path.rsplit(".", 1)[1]):
                raise ValueError(f"invalid type {path}")
            self.names(item["members"], path)

    @staticmethod
    def names(fields, path):
        if (not isinstance(fields, dict) or "" in fields
                or len({key.casefold() for key in fields}) != len(fields)):
            raise ValueError(f"ambiguous names at {path}")

    def visit(self, field, path, depth=1, stack=(), expand=False):
        self.remaining -= 1
        if depth > 16 or self.remaining < 0:
            raise ValueError(f"type limit at {path}")
        if (not isinstance(field, dict) or not isinstance(field.get("type"), str)
                or not field["type"] or type(field.get("assignable")) is not bool):
            raise ValueError(f"invalid descriptor at {path}")
        kind = field.get("kind")
        if "kind" in field and (not isinstance(kind, str) or kind not in EXTRA):
            raise ValueError(f"unknown kind at {path}")
        required = EXTRA.get(kind, ())
        allowed = {"type", "assignable", *required}
        if kind:
            allowed.add("kind")
        else:
            allowed.add("enum_values")
        if depth == 1:
            allowed.update(("declaring_class", "category", "tooltip", "default_value"))
            if kind:
                allowed.add("defaults")
        if (field.keys() - allowed or not set(required) <= field.keys()
                or (kind and "default_value" in field)):
            raise ValueError(f"invalid fields at {path}")
        if not expand:
            check_shape(field, path)
            basic = {k: v for k, v in field.items() if k not in (*required, "kind", "defaults")}
            if depth > 1:
                basic["declaring_class"] = ""
            validate_fields({"property": basic}, path)
        if expand:
            self.bytes_left -= len(json.dumps(field, ensure_ascii=False).encode("utf-8")) + len(path.encode("utf-8"))
            if self.bytes_left < 0:
                raise ValueError(f"expanded output too large at {path}")
        result = field.copy()
        if kind == "struct":
            ref = field["type_ref"]
            target = self.types.get(ref) if isinstance(ref, str) else None
            if not target or ref in stack or target["name"] != field["type"]:
                raise ValueError(f"missing, mismatched or cyclic reference at {path}: {ref}")
            members = {}
            for name, child in target["members"].items():
                value = self.visit(child, f"{path}.{name}", depth + 1, stack + (ref,), expand)
                if expand:
                    members[name] = value
            if expand:
                result["members"] = members
        elif kind == "class":
            if (not isinstance(field["base_class"], str) or not TYPE_PATH.fullmatch(field["base_class"])
                    or type(field["allow_abstract"]) is not bool):
                raise ValueError(f"invalid class at {path}")
        if kind in CHILDREN and "defaults" in field and not isinstance(field["defaults"], list):
            raise ValueError(f"invalid container defaults at {path}")
        for key in CHILDREN.get(kind, ()):
            result[key] = self.visit(field[key], f"{path}.{key}", depth + 1, stack, expand)
        if not expand and "defaults" in field:
            value = field["defaults"]
            self.default_bytes -= len(json.dumps(value, ensure_ascii=False, separators=(",", ":")).encode("utf-8"))
            if self.default_bytes < 0:
                raise ValueError(f"{path}.defaults: size limit exceeded")
            self.check_default(field, value, path + ".defaults")
        return result

    def check_default(self, field, value, path, depth=1):
        self.values_left -= 1
        if depth > 16 or self.values_left < 0:
            raise ValueError(f"{path}: default limit exceeded")
        kind = field.get("kind")
        if kind == "struct":
            members = self.types[field["type_ref"]]["members"]
            if not members or not isinstance(value, dict) or value.keys() != members.keys():
                diff = sorted(set(value) ^ set(members)) if isinstance(value, dict) else []
                location = f"{path}.{diff[0]}" if diff else path
                raise ValueError(f"{location}: expected complete structure, differing members {diff[:3]}")
            return tuple(self.check_default(child, value[name], f"{path}.{name}", depth + 1)
                         for name, child in members.items())
        if kind == "class":
            if not isinstance(value, str) or not value.startswith("/Script/") or len(value) >= 1024 or not TYPE_PATH.fullmatch(value):
                raise ValueError(f"{path}: expected native class path")
            return value.casefold()
        if kind not in CHILDREN:
            return scalar_default(field, value, path)
        if not isinstance(value, list):
            raise ValueError(f"{path}: expected array")
        keys = set()
        items = []
        for i, entry in enumerate(value):
            at = f"{path}[{i}]"
            if kind == "map":
                if not isinstance(entry, dict) or set(entry) != {"key", "value"}:
                    raise ValueError(f"{at}: expected key and value")
                key = self.check_default(field["key"], entry["key"], at + ".key", depth + 1)
                item = self.check_default(field["value"], entry["value"], at + ".value", depth + 1)
                items.append((key, item))
            else:
                key = self.check_default(field["element"], entry, at, depth + 1)
                items.append(key)
            if kind != "array":
                if key in keys:
                    raise ValueError(f"{at}: duplicate {kind} key or element")
                keys.add(key)
        return tuple(items) if kind == "array" else frozenset(items)

    def expand(self, path, entry):
        props = entry["properties"]
        if "exposed_properties" not in props:
            return entry
        fields = {name: self.visit(field, f"{path}.{name}", expand=True)
                  for name, field in props["exposed_properties"].items()}
        return dict(entry, properties=dict(props, exposed_properties=fields))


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


def validate_entry(path, entry, version, graph=None):
    types = ("Texture2D", "WidgetBlueprint")
    if version >= 2:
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
        validate_widget(path, entry, graph)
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
    if not isinstance(root, dict):
        raise ValueError("expected index object")
    keys = {"version", "assets", "types"} if root.get("version") == 3 else {"version", "assets"}
    if (set(root) != keys
            or type(root["version"]) is not int or root["version"] not in (1, 2, 3)
            or not isinstance(root["assets"], dict)):
        raise ValueError("invalid index or unsupported version")

    graph = TypeGraph(root["types"]) if root["version"] == 3 else None
    result = []
    seen = set()
    for path, entry in sorted(root["assets"].items()):
        if path.lower() in seen:
            raise ValueError(f"duplicate UE object path: {path}")
        seen.add(path.lower())
        validate_entry(path, entry, root["version"], graph)
    if graph:
        for ref, definition in graph.types.items():
            for name, member in definition["members"].items():
                graph.visit(member, f"{ref}.{name}", 2, (ref,))
        graph.remaining = 100_000

    for path, entry in sorted(root["assets"].items()):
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
            result.append(graph.expand(path, entry) if graph and not args.raw else entry)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--raw", action="store_true", help="leave v3 type references unexpanded")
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
        if len(data.encode("utf-8")) > 16 * 1024 * 1024 and not args.raw:
            raise ValueError("output exceeds 16 MiB")
        sys.stdout.buffer.write((data + "\n").encode("utf-8"))
    except (OSError, ValueError, RecursionError, RuntimeError) as exc:
        parser.exit(1, f"{args.index}: {exc}\n")


if __name__ == "__main__":
    main()
