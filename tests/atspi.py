"""Linux integration test. Run with the panels executable and a CJK font."""
import subprocess
import sys
import time

import gi
gi.require_version("Atspi", "2.0")
from gi.repository import Atspi, GLib


def wait_for(query):
    deadline = time.monotonic() + 6
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError(f"panels exited with {process.returncode}")
        while GLib.MainContext.default().iteration(False):
            pass
        result = query()
        if result:
            return result
        time.sleep(0.03)
    raise RuntimeError("AT-SPI response timed out")


def children(obj):
    return [obj.get_child_at_index(i) for i in range(obj.get_child_count())]


def find_app():
    for app in children(Atspi.get_desktop(0)):
        if app and app.get_process_id() == process.pid:
            return app
    return None


process = subprocess.Popen(sys.argv[1:3])
try:
    app = wait_for(find_app)
    assert app.get_name() == "Tessel Panels"
    window = app.get_child_at_index(0)
    rows = {r.get_accessible_id(): r for r in children(window)}
    print("AT-SPI:", {key: r.get_name() for key, r in rows.items()}, flush=True)

    def verify(a, b):
        expected = (f"计数器 A {a}", f"计数器 B {b}")
        def matches():
            return tuple(rows[k].get_name() for k in ("left/total", "right/total")) == expected
        wait_for(matches)
        time.sleep(0.06)
        assert matches()

    def click(key):
        button = rows[key]
        assert button.get_role() == Atspi.Role.PUSH_BUTTON
        assert button.get_n_actions() == 1
        assert button.do_action(0)

    verify(0, 10)
    assert rows["left/plus"].grab_focus()
    wait_for(lambda: rows["left/plus"].get_state_set().contains(Atspi.StateType.FOCUSED))
    click("left/plus")
    verify(1, 10)
    click("right/plus")
    verify(1, 11)
    click("reset")
    verify(0, 10)
    print("AT-SPI focus, independent actions and shared reset passed")
finally:
    if process.poll() is None:
        process.terminate()
    process.wait(timeout=5)
