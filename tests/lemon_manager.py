"""Headless layout and data contract. Optional second argument is Lemon's python/ directory."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

examples = Path(__file__).resolve().parents[1] / "examples"
sys.path.insert(0, str(examples))
from lemon_snapshot import snapshot

binary = Path(sys.argv[1]).resolve()
groups = ("saves", "mods", "resourcepacks", "shaderpacks")


def run(*args, ok=True):
    proc = subprocess.run([binary, *args], capture_output=True, timeout=15)
    assert (proc.returncode == 0) == ok, (args, proc.stderr)
    return proc.stdout


def inspect(*args):
    view = json.loads(run("--inspect", *args))
    rows = {r["key"]: r for r in view["rows"]}
    assert len(rows) == len(view["rows"])
    left, right = rows["search"]["bounds"], rows["mods"]["bounds"]
    assert left[0]+left[2] < right[0] and left[1] == right[1]
    widths = [rows[k]["bounds"][2] for k in groups]
    assert max(widths)-min(widths) <= 1
    return rows


def contents(rows):
    return [r["text"] for k, r in rows.items() if k.startswith("contents/")]


class Manager:
    def list_instances(self, root):
        return [p.name for p in (Path(root) / "versions").iterdir()]

    def __getattr__(self, name):
        if name not in ["get_" + key for key in groups]:
            raise AttributeError(name)
        return lambda root, instance: os.listdir(Path(root) / "versions" / instance / name[4:])


class Summaries(Manager):
    def list_instance_summaries(self, root):
        return [json.dumps({"name": name, "label": "1.21.4 • Fabric"}) for name in self.list_instances(root)]


def test(root):
    versions = root / "versions"
    versions.mkdir()
    catalog = root / "instances.txt"
    catalog.write_bytes(snapshot(Manager(), root))
    assert inspect(catalog)["instance"]["text"] == "尚未安装实例"
    (versions / "not an instance").write_text("skip")
    name = "雪地 测试🍵"
    # Force keyboard entry into a match initially outside the visible page.
    for item in [name, *[str(i)+name for i in range(14)]]:
        for kind in groups:
            target = versions / item / kind
            target.mkdir(parents=True)
            (target / (item+" "+kind)).touch()
    (versions / name / "mods" / "Z.jar").touch()
    expected = snapshot(Manager(), root)
    catalog.write_bytes(expected)
    rows = inspect(catalog, name, "mods")
    assert rows["instance"]["text"] == name
    assert contents(rows) == ["Z.jar", name+" mods"]
    assert "15" in rows["matches"]["text"] and len([k for k in rows if k.startswith("instances/")]) < 15
    assert rows["instances/15"]["focus"]
    catalog.write_bytes(snapshot(Summaries(), root))
    for kind in groups:
        rows = inspect(catalog, name, kind)
        assert rows["instance"]["text"] == name+"    /    1.21.4 • Fabric"
        assert name+" "+kind in contents(rows)
    run("--inspect", catalog, "absent", ok=False)
    run("--inspect", catalog, name, "delete", ok=False)
    for malformed in ["", "unknown", "lemon-instances-v1\nsaves missing", "lemon-instances-v1\ninstance A\ninstance A",
                      "lemon-instances-v1\ninstance x\nlabel y\nlabel z", "lemon-instances-v1\ninstance x\nmods a\tb"]:
        catalog.write_text(malformed, encoding="utf-8")
        run("--inspect", catalog, ok=False)
    if len(sys.argv) > 2:
        output = root / "actual.txt"
        env = {**os.environ, "SPECTRUM_USE_RUST": "0", "PYTHONPATH": str(Path(sys.argv[2]).resolve())}
        cmd = [sys.executable, "-B", examples / "lemon_snapshot.py", root, output]
        subprocess.run(cmd, check=True, env=env)
        assert output.read_bytes() == expected
        assert contents(inspect(output, name, "shaderpacks")) == [name+" shaderpacks"]
        assert subprocess.run(cmd, env=env, capture_output=True).returncode != 0
        assert output.read_bytes() == expected
        print("Lemon Python fallback exported matching rows without overwriting an existing catalog")


assert "海岛小镇" in contents(inspect())
assert ET.fromstring(run("--svg")).tag.endswith("svg")
with tempfile.TemporaryDirectory() as tmp:
    test(Path(tmp))
