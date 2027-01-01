"""Export a read-only catalog through Lemon's existing spectrum_core manager."""
import argparse
import json
from pathlib import Path


def field(value):
    if (not isinstance(value, str) or not value or
            any(ord(c) < 32 or 127 <= ord(c) <= 159 or c in "\u2028\u2029\ufffe\uffff" for c in value)):
        raise ValueError("Expected a nonempty single-line name or label")
    return value


def snapshot(manager, root):
    versions = root / "versions"
    if not versions.is_dir():
        raise ValueError("Expected a Minecraft directory containing versions/")
    if hasattr(manager, "list_instance_summaries"):
        rows = [json.loads(s) for s in manager.list_instance_summaries(str(root))]
    else:
        rows = [{"name": name} for name in manager.list_instances(str(root))]

    lines = ["lemon-instances-v1"]
    seen = set()
    for row in sorted(rows, key=lambda r: field(r["name"])):
        name = field(row["name"])
        if name in (".", "..") or Path(name).name != name or name in seen:
            raise ValueError("Invalid or duplicate instance name")
        seen.add(name)
        # The Python fallback also lists ordinary files under versions/.
        if not (versions / name).is_dir():
            continue
        lines.append("instance " + name)
        label = row.get("label")
        if label and label != name:
            lines.append("label " + field(label))
        for kind in ("saves", "mods", "resourcepacks", "shaderpacks"):
            contents = getattr(manager, "get_" + kind)(str(root), name)
            lines.extend(kind + " " + field(item) for item in sorted(contents))
    return ("\n".join(lines) + "\n").encode("utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("minecraft_dir", type=Path)
    parser.add_argument("output", type=Path, help="new catalog file")
    args = parser.parse_args()
    from spectrum_core import manager

    data = snapshot(manager, args.minecraft_dir)
    with args.output.open("xb") as file:
        file.write(data)


if __name__ == "__main__":
    main()
