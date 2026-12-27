"""Run with panels FONT, search_list FONT or a Flow example --list FONT in an AT-SPI session."""
import subprocess
import sys
import time
from pathlib import Path

import gi
gi.require_version("Atspi", "2.0")
from gi.repository import Atspi, GLib


def wait_for(query):
    deadline = time.monotonic() + 6
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError(f"{sys.argv[1]} exited with {process.returncode}")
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


def verify_panels(rows):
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


def verify_list(rows):
    # A 540px viewport must expose just the visible part of a million-row list.
    assert 2 < len(rows) < 20
    assert rows["chosen"].get_name() == "选中索引 -1"
    item = rows["items/rows/2"]
    assert item.get_name() == "项目 2" and item.get_role() == Atspi.Role.PUSH_BUTTON
    attrs = item.get_attributes()
    assert attrs["posinset"] == "3" and attrs["setsize"] == "1000000"
    assert item.grab_focus()
    wait_for(lambda: item.get_state_set().contains(Atspi.StateType.FOCUSED))
    assert item.get_n_actions() == 1 and item.do_action(0)
    wait_for(lambda: rows["chosen"].get_name() == "选中索引 2")
    print("AT-SPI virtual list focus and activation passed")


def verify_search(rows):
    query = rows["query"]
    assert query.get_role() == Atspi.Role.ENTRY
    assert query.get_state_set().contains(Atspi.StateType.EDITABLE)
    assert query.get_state_set().contains(Atspi.StateType.SINGLE_LINE)
    assert query.get_state_set().contains(Atspi.StateType.FOCUSABLE)
    assert rows["matches"].get_name() == "匹配行数 100000"
    attrs = rows["items/2"].get_attributes()
    assert attrs["posinset"] == "2" and attrs["setsize"] == "100000"
    assert rows["items/2"].grab_focus()
    wait_for(lambda: rows["items/2"].get_state_set().contains(Atspi.StateType.FOCUSED))
    assert rows["items/2"].do_action(0)
    wait_for(lambda: rows["chosen"].get_name() == "已选行号 2")
    assert query.grab_focus()
    wait_for(lambda: query.get_state_set().contains(Atspi.StateType.FOCUSED))
    print("AT-SPI text entry, list selection and focus return passed")


is_list = sys.argv[2:3] == ["--list"]
is_search = Path(sys.argv[1]).name == "search_list"
process = subprocess.Popen(sys.argv[1:])
try:
    app = wait_for(find_app)
    assert app.get_name() == ("Tessel Search" if is_search else "Tessel List" if is_list else "Tessel Panels")
    window = app.get_child_at_index(0)
    rows = {r.get_accessible_id(): r for r in children(window)}
    print("AT-SPI:", {key: r.get_name() for key, r in rows.items()}, flush=True)
    if is_search:
        verify_search(rows)
    elif is_list:
        verify_list(rows)
    else:
        verify_panels(rows)
finally:
    if process.poll() is None:
        process.terminate()
    process.wait(timeout=5)
