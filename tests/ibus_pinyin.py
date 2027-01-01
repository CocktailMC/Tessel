"""Exercise real IBus/XIM composition in a private Xvfb, then replay without a window."""
import argparse
import ctypes as c
import json
import os
from pathlib import Path
import resource
import subprocess
import sys
import tempfile
import time


LONG_ROW = "中国地图/" + "资料目录/" * 80 + "说明🍵.md"


def wait_for(query, process, what):
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError(f"{process.args[0]} exited with {process.returncode}")
        result = query()
        if result:
            return result
        time.sleep(0.04)
    raise RuntimeError(f"Timed out waiting for {what}")


class Keyboard:
    """XTEST sends physical keys through XIM, including keys consumed by the IME."""
    def __init__(self):
        self.x = c.CDLL("libX11.so.6")
        self.test = c.CDLL("libXtst.so.6")
        self.x.XOpenDisplay.restype = c.c_void_p
        self.x.XDefaultRootWindow.restype = c.c_ulong
        self.x.XKeysymToKeycode.restype = c.c_ubyte
        self.x.XInternAtom.restype = self.x.XGetSelectionOwner.restype = c.c_ulong
        self.display = c.c_void_p(self.x.XOpenDisplay(None))
        if not self.display:
            raise RuntimeError("Could not connect to Xvfb")
        self.root = c.c_ulong(self.x.XDefaultRootWindow(self.display))

    def xim_ready(self):
        atom = self.x.XInternAtom(self.display, b"@server=ibus", 0)
        return self.x.XGetSelectionOwner(self.display, c.c_ulong(atom))

    def window(self):
        root, parent, count = c.c_ulong(), c.c_ulong(), c.c_uint()
        children = c.POINTER(c.c_ulong)()
        self.x.XQueryTree(self.display, self.root, c.byref(root), c.byref(parent),
                          c.byref(children), c.byref(count))
        try:
            for i in range(count.value):
                name = c.c_char_p()
                window = c.c_ulong(children[i])
                if self.x.XFetchName(self.display, window, c.byref(name)):
                    title = name.value
                    self.x.XFree(name)
                    if title == b"Tessel Flow Search":
                        return window
        finally:
            if children:
                self.x.XFree(children)

    def key(self, symbol, *modifiers):
        keys = [*modifiers, symbol]
        codes = [self.x.XKeysymToKeycode(self.display, c.c_ulong(key)) for key in keys]
        if not all(codes):
            raise RuntimeError(f"Missing X keycode for {keys}")
        # XIM forwards keypresses asynchronously. If XTEST releases Ctrl
        # in the same instant, SDL can see an unmodified letter on refocus.
        # Hold the modifier across both transitions of the main key.
        for down, order in ((1, codes), (0, reversed(codes))):
            for code in order:
                self.test.XTestFakeKeyEvent(self.display, code, down, c.c_ulong(0))
                self.x.XSync(self.display, 0)
                time.sleep(0.04)
        time.sleep(0.10)

    def move(self, window, x, y):
        rx, ry, child = c.c_int(), c.c_int(), c.c_ulong()
        self.x.XTranslateCoordinates(self.display, window, self.root, x, y,
                                    c.byref(rx), c.byref(ry), c.byref(child))
        self.test.XTestFakeMotionEvent(self.display, -1, rx, ry, c.c_ulong(0))

    def click(self, window, x, y, drag_to=None, hold=0.15):
        self.move(window, x, y)
        self.test.XTestFakeButtonEvent(self.display, 1, 1, c.c_ulong(0))
        if drag_to:
            self.x.XSync(self.display, 0)
            time.sleep(0.15)
            self.move(window, *drag_to)
            self.x.XSync(self.display, 0)
            time.sleep(hold)
        self.test.XTestFakeButtonEvent(self.display, 1, 0, c.c_ulong(0))
        self.x.XSync(self.display, 0)
        time.sleep(0.35)

    def search(self, process):
        import gi
        gi.require_version("Gdk", "3.0")
        gi.require_version("Gtk", "3.0")
        from gi.repository import Gdk, Gtk
        clipboard = Gtk.Clipboard.get(Gdk.SELECTION_CLIPBOARD)
        window = wait_for(self.window, process, "Flow search window")
        time.sleep(0.5)  # SDL maps the window after Vulkan setup.
        self.x.XSetInputFocus(self.display, window, 1, c.c_ulong(0))
        self.x.XSync(self.display, 0)
        time.sleep(0.3)
        for char in "zhongguo ":
            self.key(ord(char))
        time.sleep(0.3)
        for char in "nihao":
            self.key(ord(char))
        self.key(0xff08)  # Backspace edits the composition
        self.key(0xff1b)  # Escape cancels it
        time.sleep(0.3)
        for char in "ni":
            self.key(ord(char))
        time.sleep(0.3)
        self.click(window, 50, 500)  # Blur during composition
        # Drag backwards and release over the first result. The original
        # field must still own both the selection and the next copy.
        self.click(window, 145, 46, drag_to=(30, 176))
        # Use the private display's clipboard. Restore the whole query, then
        # cut and restore a backward selection containing just the last scalar.
        ctrl, shift = 0xffe3, 0xffe1
        self.key(ord("c"), ctrl)
        wait_for(lambda: clipboard.wait_for_text() == "中国", process, "copied query")
        self.key(ord("a"), ctrl)
        self.key(0xff08)
        self.key(ord("v"), ctrl)
        self.key(0xff51, shift)  # Shift+Left
        self.key(ord("x"), ctrl)
        wait_for(lambda: clipboard.wait_for_text() == "国", process, "cut character")
        self.key(ord("v"), ctrl)
        self.key(0xff54)  # Down
        self.key(0xff54)  # Focus the long result without activating it.
        # Read the private X selection from a different process. Even a
        # successful Cut or Paste here would indicate incorrect input routing.
        self.key(ord("x"), ctrl)
        self.key(ord("v"), ctrl)
        assert clipboard.wait_for_text() == "国"
        self.key(ord("c"), ctrl)
        wait_for(lambda: clipboard.wait_for_text() == LONG_ROW, process, "complete result label")
        # Find jumps from the last result to the query. The next paste must
        # replace the selection, then composition must resume on this field.
        self.key(ord("f"), ctrl)
        time.sleep(0.2)
        self.key(ord("v"), ctrl)
        # Undo the long replacement, including Find's selection. Redo must
        # not depend on the current clipboard or commit the input twice.
        self.key(ord("z"), ctrl)
        self.key(ord("y"), ctrl)
        for char in "ni":
            self.key(ord(char))
        self.key(0xff1b)
        # Hold still beyond the left text edge after the long paste. Verify
        # the clipboard against the actual final offset, independent of FPS.
        self.click(window, 445, 46, drag_to=(30, 176), hold=0.65)
        self.key(ord("c"), ctrl)
        wait_for(lambda: clipboard.wait_for_text() != LONG_ROW, process, "scrolled selection")
        suffix = clipboard.wait_for_text()
        self.key(0xff54)
        self.key(0xff0d)  # Return
        # Reopen the blurred path at its right edge, beyond the last glyph.
        # Its offset must include the entire folded middle.
        time.sleep(0.35)
        self.click(window, 445, 46)
        # Skip the extension, then select just the filename stem.
        self.key(0xff51, ctrl)
        self.key(0xff51, ctrl)
        self.key(0xff53, ctrl, shift)
        self.key(ord("c"), ctrl)
        wait_for(lambda: clipboard.wait_for_text() == "说明🍵", process, "selected path segment")
        self.key(0xff54)
        time.sleep(0.35)
        return suffix


def verify(tape, suffix):
    lines = tape.read_text(encoding="utf-8").splitlines()
    find = next(i for i, line in enumerate(lines) if line.startswith("focus "))
    assert lines[find + 1].startswith("text 7 "), "Find must record a select-all edit"
    history = [line.split()[1] for line in lines if line.startswith(("text 16 ", "text 17 "))]
    assert history == ["16", "17"], history
    inserts = [line for line in lines if line.startswith("text 0 ")]
    assert inserts == ["text 0 -1 0 0 6:中国", "text 0 -1 0 0 6:中国", "text 0 -1 0 0 3:国",
                       f"text 0 -1 0 0 {len(LONG_ROW.encode())}:{LONG_ROW}"], inserts
    # Dictionaries and frame coalescing vary. Check the ordered states, not
    # intermediate predictions, key counts or the number of renders.
    expected = [
        ("", True, True), ("中国", False, True), ("中国", True, True),
        ("中国", False, True), ("中国", True, True), ("中国", False, False),
        ("中国", False, True), ("", False, True), ("中国", False, True),
        ("中", False, True), ("中国", False, True),
        ("中国", False, False), ("中国", False, True),
        (LONG_ROW, False, True), ("中国", False, True),
        (LONG_ROW, False, True), (LONG_ROW, True, True),
        (LONG_ROW, False, True), (LONG_ROW, False, False),
    ]
    last = None
    selected = False
    dragged = False
    reopened = []
    scrolled = []
    for line in lines:
        if not line.startswith("view "):
            continue
        rows = json.loads("{" + line[line.index(',"width"') + 1:])["rows"]
        field, matches = rows[:2]
        query, preedit, focused = field["text"], field["preedit"], bool(field["focus"])
        assert query in ("", "中国", "中", LONG_ROW) and (not preedit or focused), field
        assert 0 <= field["start"] <= len(preedit), field
        if query == LONG_ROW:
            assert matches["text"] == "匹配 1 行，共 100000 行", matches
            assert len(rows) == 4 and rows[3]["key"] == "items/rows/100000"
            assert rows[3]["text"] == LONG_ROW
            if focused and rows[2]["text"] != "尚未选择":
                assert rows[2]["text"] == "已选第 100000 行    " + LONG_ROW
                assert not preedit
                selection = (field["anchor"], field["caret"])
                if not reopened or reopened[-1] != selection:
                    reopened.append(selection)
            elif focused:
                assert field["anchor"] == len(query)
                caret = field["caret"]
                if caret != len(query):
                    assert not preedit and expected == [(LONG_ROW, False, False)], field
                    if not scrolled or caret != scrolled[-1]:
                        scrolled.append(caret)
        elif query:
            if last and last[0]["text"] == LONG_ROW:
                assert focused and (field["anchor"], field["caret"]) == (0, 2), field
            if query == "中国" and focused and (field["anchor"], field["caret"]) == (2, 0):
                assert rows[2]["text"] == "尚未选择"
                dragged = True
            if last and last[-1]["focus"] and focused:
                assert (field["anchor"], field["caret"]) == (0, len(query)), field
                selected = True
            assert matches["text"] == "匹配 2 行，共 100000 行", matches
            assert [row["key"] for row in rows[3:]] == ["items/rows/99942", "items/rows/100000"]
            assert rows[4]["text"] == LONG_ROW
        else:
            assert matches["text"] == "共 100000 行", matches
            assert 0 < len(rows[3:]) < 20 and rows[3]["key"] == "items/rows/1"
        if expected and expected[0] == (query, bool(preedit), focused):
            expected.pop(0)
        last = rows
    assert dragged, "Missing backward pointer selection"
    assert selected, "No selection after Find from the last result"
    end = len(LONG_ROW)
    assert reopened == [(end, end), (end-2, end-2), (end-6, end-6), (end-6, end-3)], reopened
    assert not any(line.startswith(("text 24 ", "text 25 ")) for line in lines)
    assert not expected, f"Missing IME states starting at {expected[0]}"
    assert len(scrolled) >= 2 and all(a - b == 1 for a, b in zip(scrolled, scrolled[1:])), scrolled
    assert suffix == LONG_ROW[scrolled[-1]:], "Copy did not use the final scrolled selection"
    assert last[2]["text"] == "已选第 100000 行    " + LONG_ROW and last[3]["focus"], last


def exercise(args, root, daemon):
    source = root / "rows.txt"
    rows = ["地球"] * 100_000
    rows[99_941], rows[-1] = "中国", LONG_ROW
    source.write_text("\n".join(rows), encoding="utf-8")
    keyboard = Keyboard()
    try:
        wait_for(keyboard.xim_ready, daemon, "IBus XIM server")
        for i, writer in enumerate(args.programs):
            tape = root / f"{i}.tape"
            cmd = [writer, "--search", args.font, source, "--record", tape]
            with subprocess.Popen(cmd, stdout=subprocess.PIPE) as app:
                try:
                    suffix = keyboard.search(app)
                finally:
                    app.terminate()  # SDL_QUIT flushes the recording
                    try:
                        output, _ = app.communicate(timeout=5)
                    except subprocess.TimeoutExpired:
                        app.kill()
                        raise
            verify(tape, suffix)
            assert app.returncode == 0 and output == f"100000\t{LONG_ROW}\n".encode(), (app.returncode, output)
            for reader in args.replay or args.programs:
                result = subprocess.check_output([reader, "--search-replay", tape, source], timeout=8)
                assert result == output, (reader, result)
            print(f"{writer} passed IBus composition, list copy, undo/redo, drag scroll and row 100000 replay", flush=True)
    finally:
        keyboard.x.XCloseDisplay(keyboard.display)


def worker(args):
    root = Path.home()
    if (root.parent != Path("/tmp") or not root.name.startswith("tessel-ibus-")
            or os.environ.get("XAUTHORITY") != str(root / "auth")
            or os.environ.get("XDG_RUNTIME_DIR") != str(root / "run")
            or not os.environ.get("DBUS_SESSION_BUS_ADDRESS")):
        raise RuntimeError("Refusing to run outside the private test session")
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    socket = root / "run" / "ibus-test"
    address = f"unix:path={socket}"
    subprocess.run(["gsettings", "set", "com.github.libpinyin.ibus-libpinyin.libpinyin",
                    "enable-cloud-input", "false"], check=True, timeout=5)
    with subprocess.Popen(["ibus-daemon", "--xim", "--emoji-extension=disable",
                           "--timeout=5000", f"--address={address}"]) as daemon:
        bus = None
        try:
            os.environ["IBUS_ADDRESS"] = address
            import gi
            gi.require_version("IBus", "1.0")
            from gi.repository import IBus
            IBus.init()
            wait_for(socket.is_socket, daemon, "IBus socket")
            bus = IBus.Bus.new()
            wait_for(lambda: bus.is_connected() and bus.name_has_owner(IBus.SERVICE_CONFIG)
                     and bus.name_has_owner(IBus.SERVICE_PANEL), daemon, "IBus config and panel")
            # The panel installs its initial keyboard asynchronously and would
            # replace libpinyin if we switched while it was still starting.
            wait_for(bus.get_global_engine, daemon, "initial keyboard")
            if not bus.set_global_engine("libpinyin") or bus.get_global_engine().get_name() != "libpinyin":
                raise RuntimeError("Could not activate IBus Intelligent Pinyin")
            exercise(args, root, daemon)
        finally:
            if bus and bus.is_connected():
                bus.exit(False)
            else:
                daemon.terminate()
            try:
                daemon.wait(timeout=5)
            except subprocess.TimeoutExpired:
                daemon.kill()
                raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("font")
    parser.add_argument("programs", nargs="+", help="native Flow examples")
    parser.add_argument("--replay", nargs="+", help="optional headless Flow examples")
    parser.add_argument("--worker", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.worker:
        return worker(args)
    # Never inherit a desktop, existing input context or personal dictionary.
    with tempfile.TemporaryDirectory(prefix="tessel-ibus-", dir="/tmp") as directory:
        root = Path(directory)
        env = {key: os.environ[key] for key in ("PATH", "USER", "VK_DRIVER_FILES", "LD_LIBRARY_PATH",
                                                "TESSEL_FALLBACK_FONTS")
               if key in os.environ}
        env.update(HOME=directory, LANG="C.UTF-8", SDL_VIDEO_DRIVER="x11", GDK_BACKEND="x11",
                   GTK_IM_MODULE="ibus", XMODIFIERS="@im=ibus", NO_AT_BRIDGE="1")
        for key, name in (("CONFIG_HOME", "config"), ("CACHE_HOME", "cache"),
                          ("DATA_HOME", "data"), ("RUNTIME_DIR", "run")):
            (root / name).mkdir(mode=0o700)
            env["XDG_" + key] = str(root / name)
        auth = root / "auth"
        auth.touch(mode=0o600)
        cmd = ["xvfb-run", "-a", "-f", auth, "-s", "-screen 0 840x740x24 -nolisten tcp",
               "dbus-run-session", "--", sys.executable, __file__, "--worker", *sys.argv[1:]]
        result = subprocess.run(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if result.returncode:
            sys.stderr.buffer.write(result.stdout)
            sys.exit(result.returncode)
        for line in result.stdout.splitlines():
            if b"passed IBus" in line:
                print(line.decode())


if __name__ == "__main__":
    main()
