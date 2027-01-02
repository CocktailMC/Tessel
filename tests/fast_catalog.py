"""Host-only file capability, with disposable data and no game installation."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

binary, view = sys.argv[1:]


def run(*options, success=True):
    output = subprocess.run([binary, view, "--go", "Library", "--size", "850", "570",
                             *options, "--inspect"], capture_output=True, timeout=15)
    assert (output.returncode == 0) == success, (options, output.stderr)
    if not success:
        assert not output.stdout
        return output.stderr
    return {row["key"]: row for row in json.loads(output.stdout)["rows"]}


def names(rows):
    return [row["text"] for key, row in rows.items() if key.startswith("instances/")]


with tempfile.TemporaryDirectory() as temp:
    path = Path(temp) / "example catalog.txt"
    catalog = ("--catalog", "catalog", path)
    assert b"failed to load source" in run(*catalog, success=False)
    for data in [b"", b"wrong\n", b"lemon-instances-v1\nmods private\n",
                 b"lemon-instances-v1\ninstance x\ninstance x\n",
                 b"lemon-instances-v1\ninstance \xff\n"]:
        path.write_bytes(data)
        message = run(*catalog, success=False)
        assert b"failed to load source" in message and b"private" not in message
    path.write_text("lemon-instances-v1\n", encoding="utf8")
    empty = run(*catalog)
    assert not names(empty) and empty["emptyCatalog"]["bounds"][3] > 0
    assert empty["noMatches"]["bounds"][3] == 0 and empty["refresh"]["bounds"][3] > 0
    lines = [f"instance demo {i}" for i in range(30)]
    lines.extend(["instance 雪原 工坊", "label 1.21.4 Fabric", "saves 森林", "mods mod.jar",
                  "resourcepacks pack.zip", "shaderpacks shader.zip"])
    path.write_bytes(("\ufefflemon-instances-v1\r\n" + "\r\n".join(lines)).encode())
    rows = run(*catalog)
    assert len(names(rows)) == 6 and rows["matches"]["text"] == "31"
    unmatched = run(*catalog, "--query", "search", "未命中")
    assert not names(unmatched) and unmatched["noMatches"]["bounds"][3] > 0
    assert unmatched["emptyCatalog"]["bounds"][3] == 0 and unmatched["matches"]["text"] == "0"
    assert names(run(*catalog, "--scroll", "instances", "200"))[-1] == "雪原 工坊    /    1.21.4 Fabric"
    picked = run(*catalog, "--click", "refresh", "--query", "search", "雪原", "--key", "Down", "--key", "Enter")
    assert picked["chosen"]["text"] == "雪原 工坊    /    1.21.4 Fabric" and not names(picked)
    sent = run(*catalog, "--click", "instances/1", "--click", "playLocal")
    assert sent["ready"]["text"] == "请求已发" and sent["notification"]["text"] == "启动请求已发出 · demo 0"
    history = run(*catalog, "--click", "instances/1", "--click", "playLocal", "--click", "chosen",
                  "--click", "instances/2", "--click", "playLocal", "--advance", "6500", "--click", "notices")
    assert history["msg0"]["text"] == "启动请求已发出 · demo 1"
    assert history["msg1"]["text"] == sent["notification"]["text"]
    switched = run(*catalog, "--click", "instances/1", "--click", "playLocal",
                   "--advance", "3300", "--click", "chosen", "--click", "instances/2")
    assert switched["chosen"]["text"] == "demo 1" and switched["ready"]["text"] == "准备就绪"
    assert switched["readyNote"]["text"] == "READY TO PLAY" and switched["notification"]["text"] == ""
    run(*catalog, "--click", "home", "--click", "playLocal", success=False)
    run(*catalog, "--click", "instances/31", success=False)
    run(*catalog, "--click", "identity", "--scroll", "instances", "1", success=False)
    # Rebinding a catalog must not transfer selection to the same row number.
    other = Path(temp) / "reordered.txt"
    updated = ("--catalog", "catalog", other)
    other.write_text("lemon-instances-v1\ninstance new\ninstance demo 0\nlabel renamed\n", encoding="utf8")
    moved = run(*catalog, "--click", "instances/1", *updated, "--click", "playLocal")
    assert moved["chosen"]["text"] == "demo 0    /    renamed"
    assert moved["notification"]["text"] == "启动请求已发出 · " + moved["chosen"]["text"]
    removed = run(*catalog, "--click", "instances/2", *updated)
    assert removed["choose"]["bounds"][3] > 0 and removed["playLocal"]["bounds"][3] == 0
    run(*catalog, "--click", "instances/2", *updated, "--click", "playLocal", success=False)
    # Catalog IDs and text line numbers are independent key spaces.
    text = Path(temp) / "lines.txt"
    text.write_text("first\nsecond\n", encoding="utf8")
    plain = ("--lines", "catalog", text)
    for old, new in [(catalog, plain), (plain, catalog), (plain, ("--lines", "catalog", other))]:
        swapped = run(*old, "--click", "instances/1", *new)
        assert swapped["choose"]["bounds"][3] > 0 and swapped["playLocal"]["bounds"][3] == 0
    assert run(*plain, "--click", "instances/1", *plain)["chosen"]["text"] == "first"
    path.write_text("\n".join(f"Item {i}" for i in range(50000)), encoding="utf8")
    rows = run("--lines", "catalog", path, "--wait", "--scroll", "instances", "49994")
    assert len(names(rows)) == 6 and rows["instances/50000"]["text"] == "Item 49999"
