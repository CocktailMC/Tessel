"""Drive the focused Fast editor, then verify the resolved input in a new process."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

binary, lemon = sys.argv[1:]


def run(*args, view=lemon, error=None):
    result = subprocess.run([binary, view, *args, "--inspect", "--record", tape],
                            capture_output=True, timeout=20)
    if error is not None:
        assert result.returncode == 1 and error in result.stderr, (args, result.stderr)
        assert not tape.exists() and not result.stdout and b"private" not in result.stderr
        return
    assert result.returncode == 0, (args, result.stderr)
    replay = subprocess.check_output([binary, view, "--replay", tape, "--inspect"], timeout=20)
    assert replay == result.stdout
    tape.unlink()
    return {row["key"]: row for row in json.loads(replay)["rows"]}


def field(rows, text, anchor, caret, preedit=""):
    row = rows["search"]
    assert row["focus"] and row["text"] == text and row["preedit"] == preedit, row
    assert (row["anchor"], row["caret"]) == (anchor, caret), row


with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    tape = root / "search.tape"
    source = root / "catalog.txt"
    source.write_text("lemon-instances-v1\n" + "".join(f"instance 雪原 {i}\n" for i in range(40)) +
                      "instance 雪山\ninstance 工坊\n", encoding="utf8")
    library = ("--size", "420", "810", "--go", "Library")
    find = (*library, "--key", "Find")
    composing = ("--catalog", "catalog", source, *find, "--type", "雪", "--compose", "yuan",
                 "--resize", "1337", "543")
    # Preedit does not filter, enter the list or submit. Commit narrows the result set.
    pending = run(*composing, "--key", "Down", "--key", "Enter")
    field(pending, "雪", 1, 1, "yuan")
    assert pending["matches"]["text"] == "41"
    for cancel in [("--compose", ""), ("--key", "Esc")]:
        field(run(*composing, *cancel), "雪", 1, 1)
    last = (*composing, "--type", "原", "--key", "Down", "--key", "End")
    rows = run(*last)
    assert rows["matches"]["text"] == "40" and rows["instances/40"]["focus"]
    assert run(*last, "--key", "Home")["instances/1"]["focus"]
    returned = (*last, "--key", "Find", "--resize", "420", "810")
    field(run(*returned), "雪原", 0, 2)
    picked = run(*returned, "--type", "工坊", "--key", "Down", "--key", "Enter", "--click", "playLocal")
    assert picked["chosen"]["text"] == "工坊" and picked["notification"]["text"] == "启动请求已发出 · 工坊"

    # Match the SDL keyboard test. Anchors and carets count Unicode scalars.
    end = (*find, "--type", "雪🍵山", "--key", "Home", "--key", "Right", "--key", "ShiftEnd")
    field(run(*end), "雪🍵山", 1, 3)
    field(run(*end, "--compose", "yuan", "--key", "Down", "--type", "原", "--key", "ShiftHome"), "雪原", 2, 0)
    path = (*find, "--type", "文档/a🍵.md", "--key", "SegmentLeft", "--key", "SegmentLeft",
            "--key", "ShiftSegmentRight")
    field(run(*path), "文档/a🍵.md", 3, 5)
    field(run(*path, "--type", "报告", "--key", "SegmentLeft", "--key", "ShiftRight"), "文档/报告.md", 3, 4)
    deleting = (*library, "--query", "search", "雪🍵山", "--key", "Left", "--key", "Delete",
                "--key", "End", "--key", "ShiftLeft", "--key", "Backspace")
    field(run(*deleting, "--key", "Undo"), "雪🍵", 2, 1)
    field(run(*deleting, "--key", "Undo", "--key", "Redo"), "雪", 1, 1)
    field(run(*deleting, "--key", "SelectAll", "--type", "林地"), "林地", 2, 2)

    menu = (*find, "--click", "identity")
    assert run(*menu, "--key", "End")["closeAccount"]["focus"]
    assert run(*menu, "--key", "End", "--key", "Home")["changeUser"]["focus"]
    for blocked in [(), menu, (*menu, "--key", "Enter"), composing]:
        run(*blocked, "--key", "Find", error=b"no available search target")
    run(*library, "--type", "private", error=b"focused field")
    run(*menu, "--type", "private", error=b"focused field")
    run(*last, "--key", "Delete", error=b"focused field")
    run(*composing, "--query", "search", "private", error=b"focused field")
    run(*find, "--type", "", error=b"nonempty")
    run(*find, "--compose", "private\ntext", error=b"single-line")
    run(*find, "--key", "ShiftUndo", error=b"unknown key")

    two = root / "two.fast"
    two.write_text('view Two(240,100) { SearchBox a=new(0,0,240,40){Text="A"}; '
                   'SearchBox b=new(0,50,240,40){Text="B"}; }', encoding="utf8")
    run("--key", "Find", view=two, error=b"no available search target")
    rows = run("--query", "b", "before", "--key", "Find", "--type", "after", view=two)
    assert rows["b"]["focus"] and rows["b"]["text"] == "after" and not rows["a"]["text"]
