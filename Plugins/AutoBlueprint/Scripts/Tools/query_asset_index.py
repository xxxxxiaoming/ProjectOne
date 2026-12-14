"""Read the committed AutoBlueprint texture index without loading UE assets."""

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


def validate_entry(path, entry):
    object_path(path)
    if not isinstance(entry, dict) or set(entry) != {"name", "object_path", "type", "properties"}:
        raise ValueError(f"invalid asset fields: {path}")
    if (entry["object_path"] != path or entry["name"] != path.split(".")[1]
            or entry["type"] != "Texture2D"):
        raise ValueError(f"inconsistent or unsupported asset: {path}")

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
            or type(root["version"]) is not int or root["version"] != 1
            or not isinstance(root["assets"], dict)):
        raise ValueError("invalid index or unsupported version")

    result = []
    seen = set()
    for path, entry in sorted(root["assets"].items()):
        if path.lower() in seen:
            raise ValueError(f"duplicate UE object path: {path}")
        seen.add(path.lower())
        validate_entry(path, entry)
        props = entry["properties"]
        if (args.name is not None and entry["name"] != args.name
                or args.type is not None and entry["type"] != args.type
                or args.object_path is not None and path != args.object_path
                or args.directory is not None and not path.startswith(args.directory)
                or args.source is not None and props.get("source_file") != args.source
                or args.hash is not None and props.get("source_hash", "").lower() != args.hash):
            continue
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
    args = parser.parse_args()
    try:
        data = json.dumps(query(args), ensure_ascii=False, indent=2, sort_keys=True)
        sys.stdout.buffer.write((data + "\n").encode("utf-8"))
    except (OSError, ValueError, RecursionError) as exc:
        parser.exit(1, f"{args.index}: {exc}\n")


if __name__ == "__main__":
    main()
