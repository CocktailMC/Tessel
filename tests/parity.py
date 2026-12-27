"""Replay panel and virtual-list tapes to every frame boundary in each language."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET


def output(*cmd):
    return subprocess.check_output(cmd, timeout=15).replace(b"\r\n", b"\n")


def verify(exes):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "panels.tape"
        frames = output(exes[0], "--record", path).splitlines()
        # This fixture has one line per command (no embedded newlines).
        tape = path.read_bytes().splitlines(keepends=True)
        ends = [i+1 for i, line in enumerate(tape) if line.startswith(b"view ")]
        expected = [(0, 10), (1, 10), (1, 11), (0, 10), (2, 10)]
        assert len(ends) == len(expected)
        for i, (end, counts) in enumerate(zip(ends, expected)):
            path.write_bytes(b"".join(tape[:end])+b"finish\n")
            runs = [output(exe, "--replay", path) for exe in exes]
            assert all(data == runs[0] for data in runs), f"language mismatch at frame {i}"
            values, raw, svg = runs[0].split(b"\n", 2)
            assert tuple(map(int, values.split())) == counts
            assert raw == frames[i], f"replay drift at frame {i}"
            view = json.loads(raw)
            assert view["frame"] == i
            assert [int(r["text"]) for r in view["rows"] if r["role"]==1] == list(counts)
            assert ET.fromstring(svg).tag == "{http://www.w3.org/2000/svg}svg"
            print(i, counts, view["trace"])


def verify_lists(exes):
    # (first visible index, selected index, focused index)
    expected = [
        (0, -1, None),
        (741000, -1, None),
        (741000, 741001, 741001),
        (741001, 741001, 741001),
        (741001, 741002, 741002),
        (741004, 741002, 741005),
        (741006, 741002, 741008),
        (741006, 741008, 741008),
        (741003, 741008, 741005),
        (0, 741008, 0),
        (999997, 741008, 999999),
        (999997, 999998, 999998),
        (999999, 999998, None),
        (999999, 999999, None),
        (0, 999999, None),
    ]
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "list.tape"
        frames = output(exes[0], "--list-record", path).splitlines()
        tape = path.read_bytes().splitlines(keepends=True)
        ends = [i+1 for i, line in enumerate(tape) if line.startswith(b"view ")]
        assert len(ends) == len(expected) == len(frames)
        for i, (end, (first, selected, focused)) in enumerate(zip(ends, expected)):
            path.write_bytes(b"".join(tape[:end])+b"finish\n")
            runs = [output(exe, "--list-replay", path) for exe in exes]
            assert all(data == runs[0] for data in runs), f"list mismatch at frame {i}"
            values, raw, svg = runs[0].split(b"\n", 2)
            assert tuple(map(int, values.split())) == (first, selected)
            assert raw == frames[i], f"list replay drift at frame {i}"
            header, *items = json.loads(raw)["rows"]
            indices = range(first, min(1_000_000, first+3))
            assert header["text"] == str(selected)
            assert [r["key"] for r in items] == [f"items/rows/{n}" for n in indices]
            assert [r["key"] for r in items if r["focus"]] == (
                [] if focused is None else [f"items/rows/{focused}"]
            )
            text = ET.fromstring(svg).findall(".//{http://www.w3.org/2000/svg}text")
            assert [e.text for e in text] == [str(selected), *(f"项目 {n}" for n in indices)]


if __name__ == "__main__":
    verify(sys.argv[1:])
    verify_lists(sys.argv[1:])
