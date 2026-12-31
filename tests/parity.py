"""Replay panels, lists, text and search to every view boundary in each language."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET


def output(*cmd):
    return subprocess.check_output(cmd, timeout=15).replace(b"\r\n", b"\n")


def verify_existing_recordings(exes):
    with tempfile.TemporaryDirectory() as tmp:
        dest = Path(tmp) / "existing.tape"
        sentinel = b"another session"
        dest.write_bytes(sentinel)
        for exe in exes:
            modes = ["--text-record"]
            if exe == exes[0]:
                modes += ["--record", "--list-record", "--search-record"]
            for mode in modes:
                result = subprocess.run([exe, mode, dest], capture_output=True, timeout=15)
                assert result.returncode > 0 and b"new path" in result.stderr, (exe, mode, result.stderr)
                assert dest.read_bytes() == sentinel and list(dest.parent.iterdir()) == [dest]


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


def verify_text(exes):
    # Graph ticks and view updates differ when only an IME candidate changes.
    # (tick, committed value, last fragment, insertions, submits, anchor, caret)
    expected = [
        (0, "", "", 0, 0, 0, 0),
        (0, "", "", 0, 0, 0, 0),
        (1, "蓝蓝", "蓝", 2, 0, 2, 2),
        (2, "蓝蓝🍵A", "🍵A", 3, 0, 4, 4),
        (3, "蓝蓝🍵A", "🍵A", 3, 0, 1, 3),
        (3, "蓝蓝🍵A", "🍵A", 3, 0, 1, 3),
        (4, "蓝绿A", "绿", 4, 1, 2, 2),
        (5, "绿", "绿", 4, 1, 1, 1),
        (6, "<&", "<&", 5, 1, 2, 2),
        (7, "<&", "<&", 5, 1, 2, 1),
        (8, "<&", "<&", 5, 1, 2, 2),
    ]
    with tempfile.TemporaryDirectory() as tmp:
        recordings = []
        for i, exe in enumerate(exes):
            path = Path(tmp) / f"text-{i}.tape"
            frames = output(exe, "--text-record", path).splitlines()
            recordings.append((frames, path.read_bytes()))
        assert all(record == recordings[0] for record in recordings), "text recorders differ"
        frames, raw_tape = recordings[0]
        assert b"ignored" not in raw_tape
        tape = raw_tape.splitlines(keepends=True)
        ends = [i+1 for i, line in enumerate(tape) if line.startswith(b"view ")]
        assert len(ends) == len(expected) == len(frames)
        prefix = Path(tmp) / "prefix.tape"
        for i, (end, state) in enumerate(zip(ends, expected)):
            tick, value, fragment, inserts, submits, anchor, caret = state
            prefix.write_bytes(b"".join(tape[:end])+b"finish\n")
            runs = [output(exe, "--text-replay", prefix) for exe in exes]
            assert all(data == runs[0] for data in runs), f"text replay mismatch at view {i}"
            actual, last, counts, raw, svg = runs[0].split(b"\n", 4)
            assert (actual.decode(), last.decode()) == (value, fragment)
            assert tuple(map(int, counts.split())) == (len(value), inserts, submits)
            assert raw == frames[i], f"text snapshot drift at view {i}"
            view = json.loads(raw)
            assert view["frame"] == tick
            row = view["rows"][0]
            assert row["key"] == "query/field" and row["role"] == 3 and not row["invoke"]
            assert (row["text"], row["anchor"], row["caret"]) == (value, anchor, caret)
            assert row["focus"] == (0 < i < 10)
            preedit = {1: ("lan", 1, 2), 5: ("lv", 2, 0)}.get(i, ("", 0, 0))
            assert (row["preedit"], row["start"], row["length"]) == preedit
            visible = {0: "输入文字，按回车提交", 1: "lan", 5: "蓝lvA"}.get(i, value)
            text = ET.fromstring(svg).findall(".//{http://www.w3.org/2000/svg}text")
            assert [e.text for e in text] == [
                visible, "字符数", str(len(value)), "插入次数", str(inserts), "提交次数", str(submits)
            ]

        # Append history commands to the existing replacement frame. The
        # unchanged recorder fixture must remain readable by earlier clients.
        batch = b"".join(tape[:ends[6]])
        for command, value in [(16, "蓝蓝🍵A"), (17, "蓝绿A")]:
            batch += f"text {command} -1 0 0 0:\ntick\n".encode()
            if command == 17:
                batch += tape[ends[6]-1]  # redo restores the entire view
            prefix.write_bytes(batch + b"finish\n")
            runs = [output(exe, "--text-replay", prefix) for exe in exes]
            assert all(run == runs[0] for run in runs)
            actual, last, counts, *_ = runs[0].split(b"\n", 4)
            assert (actual.decode(), last.decode()) == (value, "绿")
            assert tuple(map(int, counts.split())) == (len(value), 4, 1)


def verify_search(exes):
    # (matches, first display index, selected key, visible keys, focus)
    end = 2**32 - 1
    expected = [
        (100000, 0, -1, [1, 2, 3], None),
        (100000, 74100, -1, [74101, 74102, 74103], None),
        (100000, 74100, -1, [74101, 74102, 74103], "field"),
        (50000, 0, -1, [1, 3, 5], 1),
        (50000, 0, 1, [1, 3, 5], 1),
        (50000, 49997, 1, [99995, 99997, 99999], 99999),
        (50000, 49997, 99999, [99995, 99997, 99999], 99999),
        (3, 0, 99999, [7, 99999, end], 99999),
        (3, 0, 99999, [99999, 7, end], 99999),
        (3, 0, 99999, [99999, 7, end], 99999),
        (3, 0, 7, [99999, 7, end], 7),
        (0, 0, 7, [], "field"),
        (4, 0, 7, [99999, 7, 42], "field"),
        (4, 1, 7, [7, 42, end], end),
        (4, 1, end, [7, 42, end], end),
        (0, 0, end, [], None),
    ]
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "search.tape"
        frames = output(exes[0], "--search-record", path).splitlines()
        tape = path.read_bytes().splitlines(keepends=True)
        # The 100k initial rows are provided by each program, not serialized per view.
        assert path.stat().st_size < 256_000
        ends = [i+1 for i, line in enumerate(tape) if line.startswith(b"view ")]
        assert len(ends) == len(expected) == len(frames)
        ids = {}
        for i, (stop, state) in enumerate(zip(ends, expected)):
            count, first, selected, keys, focus = state
            path.write_bytes(b"".join(tape[:stop])+b"finish\n")
            runs = [output(exe, "--search-replay", path) for exe in exes]
            assert all(data == runs[0] for data in runs), f"search mismatch at view {i}"
            values, raw, svg = runs[0].split(b"\n", 2)
            assert tuple(map(int, values.split())) == (count, first, selected)
            assert raw == frames[i], f"search snapshot drift at view {i}"
            rows = json.loads(raw)["rows"]
            summary, choice = rows[1:3]
            assert [summary["key"], choice["key"]] == ["items/matches", "items/chosen"]
            assert not any(r["invoke"] or r["focus"] for r in (summary, choice))
            total = 100000 if i < 7 else 4 if i < 15 else 0
            description = f"共 {total} 行"
            if not total:
                description = "列表为空"
            elif not count:
                description = "没有匹配项，请尝试其他关键词"
            elif count != total:
                description = f"匹配 {count} 行，" + description
            assert summary["text"] == description
            if selected == -1:
                assert choice["text"] == "尚未选择"
            elif i < 7:
                assert choice["text"] == f"已选第 {selected} 行    蓝色 #{selected}"
            else:
                assert choice["text"] == [
                    "已选第 2 行    蓝色同名", "已选第 1 行    蓝色改名", "已选第 1 行    蓝色改名",
                    "已选第 2 行    蓝色同名", "已选第 2 行（不在结果中）    蓝色同名",
                    "已选第 2 行    蓝色同名", "已选第 2 行    蓝色同名", "已选第 4 行    蓝色终点",
                    "已选条目已移除",
                ][i-7]
            items = rows[3:]
            assert [r["key"] for r in items] == [f"items/rows/{k}" for k in keys]
            focused = [r["key"].split("/")[-1] for r in rows if r["focus"]]
            assert focused == ([] if focus is None else [str(focus)])
            for k, row in zip(keys, items):
                assert ids.setdefault(k, row["id"]) == row["id"]
            assert len(set(ids.values())) == len(ids)
            if i == 2:
                assert rows[0]["preedit"] == "lan" and not rows[0]["text"]
            if i in (7, 8):
                assert items[0]["text"] == ("蓝色同名" if i == 7 else "蓝色改名")
                assert items[1]["text"] == "蓝色同名"
            text = [e.text for e in ET.fromstring(svg).findall(".//{http://www.w3.org/2000/svg}text")]
            assert summary["text"] in text and choice["text"] in text
            assert ("↑ ↓ 浏览   Enter 选中" in text) == bool(count)
            labels = []
            for row in items:
                if row["focus"]:
                    labels.append("Ctrl+C 复制")
                labels.append(row["text"])
            if labels:
                assert text[-len(labels):] == labels


def verify_files(exes):
    with tempfile.TemporaryDirectory() as tmp:
        source = Path(tmp) / "list data.txt"

        def pick(expected, *args):
            for exe in exes:
                result = output(exe, "--search-pick", source, *args)
                assert result == expected.encode(), (exe, args, result)

        def reject(path, *args, message=b""):
            for exe in exes:
                p = subprocess.run([exe, "--search-pick", path, *args], capture_output=True, timeout=15)
                assert p.returncode > 0 and not p.stdout and p.stderr, (exe, path, args, p)
                assert message in p.stderr, (exe, args, p.stderr)

        reject(source, "missing")
        reject(Path(tmp), "directory")
        if sys.platform.startswith("linux"):
            # Sparse, rejected before any file-sized allocation or scan.
            with source.open("wb") as stream:
                stream.truncate(2**31)
            reject(source, "", message=b"too large")
        source.write_bytes(b"")
        pick("", "")
        source.write_bytes(b"\xef\xbb\xbf")
        pick("", "")
        # Split a CRLF, a four-byte scalar, and an invalid sequence at the
        # reader's 64 KiB boundary. A BOM elsewhere is part of the label.
        block = 64 * 1024
        first = "x" * (block - 1)
        source.write_bytes((first + "\r\n\n\ufeff尾\n").encode())
        pick("1\t" + first + "\n", "xx")
        pick("2\t\n", "", "2")
        pick("3\t\ufeff尾\n", "尾")
        prefix = b"a\n" + b"x" * (2 * block - 4)
        source.write_bytes(prefix + "🍵末".encode())
        pick("2\t" + prefix[2:].decode() + "🍵末\n", "末")
        source.write_bytes(prefix + b"\xf0\x9f\na")
        reject(source, "a", message=b"line 2")
        source.write_bytes(b"x" * (block - 1) + b"\r")
        reject(source, "", message=b"line 1")
        source.write_bytes(b"x" * (block - 1) + b"\n")
        pick("", "", "2")
        # A long printable prefix must not hide a control in the same
        # machine word, even on a line that the query would never select.
        path = " ~目录/" + "package-" * 12 + "🍵/header.hpp~ "
        prefix = ("\ufeff" + path + "\r\n\n").encode()
        source.write_bytes(prefix + b" ~" * 64)
        pick("1\t" + path + "\n", "header")
        for control in (b"\x1f", b"\x7f", b"\xc2\x9f", b"\xe2\x80\xa9"):
            source.write_bytes(prefix + b"x" * 63 + control + b" " * 32)
            reject(source, "header", message=b"line 3")
        # Repeated prefixes force the long-pattern fallback. Preserve the
        # original line number when duplicate labels match at their end.
        line = "日志" * 12000 + "尾"
        query = "日志" * 512
        source.write_bytes((line + "\r\n短行\n" + line).encode())
        pick("", query + "未")
        pick("3\t" + line + "\n", query + "尾", "2")
        fixture = "\ufeff 前后空格 \r\n蓝🍵\r\n\n蓝🍵\n<&>ABC\n尾行".encode()
        source.write_bytes(fixture)
        pick("1\t 前后空格 \n", "")
        pick("2\t蓝🍵\n", "蓝")
        pick("3\t\n", "", "3")
        pick("4\t蓝🍵\n", "🍵", "2")
        pick("5\t<&>ABC\n", "<&>")
        pick("6\t尾行\n", "行")
        pick("", "abc")
        pick("", "蓝", "3")
        pick("", "", "2147483647")
        for rank in ("", "0", "-1", "+1", " 1", "1.5", "2x", "2147483648", "9" * 40):
            reject(source, "", rank)
        reject(source, "x\ny")
        assert source.read_bytes() == fixture
        for bad in (b"\xff", b"\x00", b"\r", b"\t", b"\xc0\x80", b"\xe4\xb8"):
            source.write_bytes(b"ok\r\nfine\n" + bad)
            reject(source, "ok", message=b"line 3")
        source.write_bytes("".join(f"条目 #{n}\r\n" for n in range(1, 100001)).encode())
        pick("99942\t条目 #99942\n", "42", "3970")
        pick("", "42", "3971")
        pick("100000\t条目 #100000\n", "", "100000")
        pick("", "", "100001")


def verify_file_recordings(exes):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        source, equivalent, changed = (root / name for name in ("original.txt", "copy.txt", "edited.txt"))
        rows = [f"条目 #{n}" for n in range(1, 100001)]
        fixture = ("\ufeff" + "\r\n".join(rows) + "\r\n").encode()
        source.write_bytes(fixture)
        equivalent.write_bytes("\n".join(rows).encode())

        def reject(*args):
            for exe in exes:
                p = subprocess.run([exe, *args], capture_output=True, timeout=15)
                assert p.returncode > 0 and not p.stdout and p.stderr, (exe, args, p)

        def session(expected, *args):
            tapes = []
            for index, exe in enumerate(exes):
                dest = root / f"session {index}.tape"
                result = output(exe, "--search-pick", source, *args, "--record", dest)
                assert result == expected.encode(), (exe, args, result)
                tapes.append(dest.read_bytes())
                dest.unlink()
            # Every language writes the same tape, so replay that tape with all readers.
            assert all(tape == tapes[0] for tape in tapes)
            tape = tapes[0]
            assert tape.startswith(b"TESSEL/2 ") and len(tape) < 64 * 1024
            assert b"original.txt" not in tape and rows[50100].encode() not in tape
            path.write_bytes(tape)
            for exe in exes:
                result = output(exe, "--search-replay", path, equivalent)
                assert result == expected.encode(), (exe, args, result)
            return tape

        path = root / "search.tape"
        session("1\t条目 #1\n", "")
        session("", "没有结果")
        session("", '{"key":"matches","op":"map"')
        session("", "42", "3971")
        tape = session("99942\t条目 #99942\n", "42", "3970")
        # Neither row is visible or a match. The view snapshots alone would still agree.
        rows[50100], rows[50101] = rows[50101], rows[50100]
        changed.write_bytes("\n".join(rows).encode())
        reject("--search-replay", path, changed)
        rows[50100] = "另一条目"
        changed.write_bytes("\n".join(rows).encode())
        reject("--search-replay", path, changed)
        reject("--search-replay", path)
        reject("--search-pick", source, "42", "--record", source)
        reject("--search-pick", source, "42", "--record", path)
        assert source.read_bytes() == fixture and path.read_bytes() == tape
        path.unlink()
        reject("--search-pick", source, "bad\nquery", "--record", path)
        assert not path.exists()
        reject("--search-replay", path, source)
        path.write_bytes(tape[:-4])
        reject("--search-replay", path, source)
        with path.open("wb") as f:
            f.truncate(64 * 1024 * 1024 + 1)
        for exe in exes:
            for mode in ("--replay", "--list-replay", "--text-replay", "--search-replay"):
                p = subprocess.run([exe, mode, path], capture_output=True, timeout=15)
                assert p.returncode > 0 and not p.stdout and b"recording too large" in p.stderr, (exe, mode, p)
        assert not list(root.glob(".tessel-*.tmp"))

        # Four large views, a short selected result and a late mismatch.
        path.unlink()
        source.write_bytes("蓝色一\n蓝色二\n蓝色三".encode() + b"&" * (128 * 1024))
        expected = "2\t蓝色二\n".encode()
        assert output(exes[0], "--search-pick", source, "蓝", "2", "--record", path) == expected
        large = path.read_bytes()
        assert large.count(b"\nview ") == 4 and len(large) > 3 * 1024 * 1024
        for exe in exes:
            assert output(exe, "--search-replay", path, source) == expected
        at = large.rindex(b"\\u0026")
        path.write_bytes(large[:at] + b"\\u0027" + large[at+6:])
        reject("--search-replay", path, source)

        # The first visible row expands past 16 MiB in JSON. The same
        # file remains searchable, and no client saves a partial recording.
        path.unlink()
        source.write_bytes(b"&" * (3 * 1024 * 1024) + b"\ntarget")
        for exe in exes:
            assert output(exe, "--search-pick", source, "target") == b"2\ttarget\n"
            p = subprocess.run([exe, "--search-pick", source, "target", "--record", path],
                               capture_output=True, timeout=15)
            assert p.returncode > 0 and b"recording field too large" in p.stderr, (exe, p)
            assert not p.stdout and not path.exists()


if __name__ == "__main__":
    verify_existing_recordings(sys.argv[1:])
    verify(sys.argv[1:])
    verify_lists(sys.argv[1:])
    verify_text(sys.argv[1:])
    verify_search(sys.argv[1:])
    verify_files(sys.argv[1:])
    verify_file_recordings(sys.argv[1:])
