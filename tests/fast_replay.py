"""Round-trip Fast views in separate processes with only disposable data."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

binary, examples = sys.argv[1:]


def run(view, *args, error=None):
    result = subprocess.run([binary, Path(examples) / (view + ".fast"), *args],
                            capture_output=True, timeout=20)
    if error is not None:
        assert result.returncode == 1 and not result.stdout and error in result.stderr, (args, result)
    else:
        assert result.returncode == 0 and result.stdout, (args, result.stderr)
    return result.stdout


with tempfile.TemporaryDirectory() as temp:
    root = Path(temp)
    source = root / "local sample.txt"
    source.write_text("lemon-instances-v1\ninstance 林地\ninstance 雪原\nlabel 1.21.4 Fabric\n"
                      "mods hidden.jar\n", encoding="utf8")
    session = root / "launch session.tape"
    # Focus a match in portrait, activate after reflow, then reopen the history
    # after the toast expires. Both --set writes belong to the initial batch.
    actions = ("--size", "420", "810", "--set", "runtime", "Java 23", "--catalog", "catalog", source,
               "--theme", "Dark", "--go", "Library", "--click", "refresh", "--query", "search", "雪",
               "--key", "Down", "--resize", "1337", "543", "--key", "Enter", "--click", "playLocal",
               "--resize", "420", "810", "--advance", "3300", "--click", "notices", "--set", "runtime", "Java 25")
    sample = ("--asset", "sheet", "test-sheet.png", "--reduce-motion", "--svg")
    svg = run("lemon", *actions, *sample)
    live = run("lemon", *actions, "--inspect", "--record", session)
    source.unlink()
    tape = session.read_bytes()
    assert b"local sample.txt" not in tape and b"hidden.jar" not in tape
    assert b"\nview 1337 543 " in tape and tape.endswith(b"finish\n")
    offline = ("--replay", session)
    assert run("lemon", *offline, "--inspect") == live
    assert run("lemon", *offline, *sample) == svg
    assert b"#17181b" in svg and b"test-sheet.png" in svg
    data = json.loads(live)
    rows = {row["key"]: row for row in data["rows"]}
    assert (data["width"], data["height"]) == (420, 810)
    assert rows["java"]["text"] == "Java 25" and rows["search"]["text"] == "雪"
    assert rows["chosen"]["text"] == "雪原    /    1.21.4 Fabric"
    assert rows["ready"]["text"] == "请求已发" and rows["notification"]["text"] == ""
    assert rows["msg0"]["text"] == "启动请求已发出 · " + rows["chosen"]["text"]
    assert rows["closeInbox"]["focus"] and not rows["playLocal"]["invoke"]

    # Tap outside the original size, replay open layers, and resample motion.
    for view, commands, text in [
        ("counter", ["--size", "360", "640", "--resize", "1024", "480", "--tap", "520", "330"], "第二次"),
        ("navigation", ["--click", "more", "--key", "Enter"], "保存当前草稿"),
        ("adaptive", ["--theme", "Night", "--query", "query", "樱", "--resize", "360", "420"], "樱庭物语"),
        ("motion", ["--click", "replay", "--click", "replay", "--click", "six"], "Underline"),
    ]:
        path = root / (view + ".tape")
        original = run(view, "--record", path, *commands, "--svg", "--time", "765")
        assert text.encode() in original and run(view, "--time", "765", "--replay", path, "--svg") == original
        if view == "motion":
            assert run(view, "--replay", path, "--svg", "--time", "100") != original

    lines = root / "lines.tape"
    source.write_text("".join(f"row {i}\n" for i in range(1000)), encoding="utf8")
    result = run("list", "--lines", "files", source, "--scroll", "matches", "995", "--record", lines, "--svg")
    source.unlink()
    assert b"row 999" in result and run("list", "--svg", "--replay", lines) == result

    # Reject extra input even before the flag, without touching the catalog or
    # publishing a partial file. A graph-only recording cannot supply a view.
    new = root / "unused.tape"
    for extra in [("--size", "420", "810"), ("--set", "runtime", "test"), ("--resize", "420", "810"),
                  ("--key", "Find"), ("--type", "test"), ("--compose", "test"),
                  ("--click", "identity"), ("--catalog", "catalog", source), ("--advance", "1")]:
        run("lemon", *extra, *offline, error=b"recorded inputs")
    run("lemon", *offline, "--wait", error=b"recorded inputs")
    for other in [offline, ("--record", new)]:
        run("lemon", *offline, *other, error=b"only one")
        run("lemon", "--run", "unused", *other, "--inspect", error=b"headless")
    run("lemon", "--record", new, "--record", session, error=b"only one")
    run("lemon", "--record", new, "--catalog", "catalog", source, error=b"failed to load")
    run("lemon", "--record", new, "--resize", "420", "0", error=b"out of range")
    run("lemon", "--record", new, "--click", "missing", error=b"unavailable")
    run("lemon", "--record", session, error=b"new path")
    assert session.read_bytes() == tape and not new.exists() and not source.exists()
    run("counter", *offline, error=b"initial graph mismatch")
    broken = root / "broken.tape"
    broken.write_bytes(tape[:-7])
    run("lemon", "--replay", broken, error=b"truncated")
    broken.write_bytes(tape.split(b"\n", 1)[0] + b"\nfinish\n")
    run("lemon", "--replay", broken, error=b"final view")
