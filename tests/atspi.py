"""Run with panels, search_list, lemon_manager, Fast Lemon or Flow."""
import subprocess
import sys
import tempfile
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


def verify_fast(rows):
    def has(key, state):
        return rows[key].get_state_set().contains(state)

    assert has("alpine", Atspi.StateType.SELECTED)
    assert has("cherry", Atspi.StateType.SELECTABLE)
    assert rows["cherry"].do_action(0)
    wait_for(lambda: rows["current"].get_name() == "樱庭物语")
    wait_for(lambda: has("cherry", Atspi.StateType.SELECTED))
    assert not has("alpine", Atspi.StateType.SELECTED)
    assert rows["home"].grab_focus()
    wait_for(lambda: has("home", Atspi.StateType.FOCUSED))
    assert has("cherry", Atspi.StateType.SELECTED)
    assert rows["preferences"].do_action(0)
    wait_for(lambda: not has("launch", Atspi.StateType.SHOWING))
    assert not has("launch", Atspi.StateType.FOCUSABLE)
    assert rows["silent"].do_action(0)
    wait_for(lambda: has("silent", Atspi.StateType.SELECTED))
    assert rows["themeMode"].do_action(0)
    wait_for(lambda: has("themeMode", Atspi.StateType.SELECTED))
    assert rows["library"].do_action(0)
    wait_for(lambda: has("search", Atspi.StateType.SHOWING))
    field = rows["search"]
    assert field.grab_focus()
    assert field.set_text_contents("机械")
    wait_for(lambda: not has("pickCherry", Atspi.StateType.SHOWING))
    assert has("pickWorkshop", Atspi.StateType.SHOWING)
    assert not has("pickCherry", Atspi.StateType.FOCUSABLE)
    assert rows["pickWorkshop"].do_action(0)
    wait_for(lambda: rows["current"].get_name() == "机械工坊")
    assert not has("search", Atspi.StateType.FOCUSABLE)
    assert rows["identity"].do_action(0)
    wait_for(lambda: has("changeUser", Atspi.StateType.FOCUSED))
    assert rows["accountMenu"].get_role() == Atspi.Role.POPUP_MENU
    assert rows["changeUser"].get_role() == Atspi.Role.MENU_ITEM
    assert rows["changeUser"].do_action(0)
    wait_for(lambda: has("cancelSwitch", Atspi.StateType.FOCUSED))
    assert rows["switchPrompt"].get_role() == Atspi.Role.DIALOG
    assert has("switchPrompt", Atspi.StateType.MODAL)
    for key in ("home", "launch", "changeUser"):
        assert not has(key, Atspi.StateType.FOCUSABLE)
        assert not rows[key].grab_focus() and not rows[key].do_action(0)
    assert rows["cancelSwitch"].do_action(0)
    wait_for(lambda: has("changeUser", Atspi.StateType.FOCUSED))
    assert rows["changeUser"].do_action(0)
    wait_for(lambda: has("confirmSwitch", Atspi.StateType.FOCUSABLE))
    assert rows["confirmSwitch"].do_action(0)
    wait_for(lambda: has("identity", Atspi.StateType.FOCUSED))
    assert rows["identity"].get_name() == "本地用户"
    assert rows["notification"].get_role() == Atspi.Role.NOTIFICATION
    assert rows["notices"].do_action(0)
    wait_for(lambda: has("closeInbox", Atspi.StateType.FOCUSED))
    assert rows["msg0"].get_name() == "已切换本地用户"
    assert rows["readInbox"].do_action(0)
    wait_for(lambda: rows["unread"].get_name() == "0")
    assert rows["clearInbox"].do_action(0)
    wait_for(lambda: has("emptyInbox", Atspi.StateType.SHOWING))
    assert rows["closeInbox"].do_action(0)
    wait_for(lambda: has("notices", Atspi.StateType.FOCUSED))
    print("Fast search, selection, nested focus, dialog isolation and notifications passed")


def verify_fast_catalog(window, rows, source):
    def items():
        return {row.get_accessible_id(): row for row in children(window)
                if row.get_accessible_id().startswith("instances/")}

    def state(row, kind):
        return row.get_state_set().contains(kind)

    wait_for(lambda: len(items()) == 6)
    assert "instances/51" not in items()
    query = rows["search"]
    assert query.grab_focus() and query.set_text_contents("无匹配")
    wait_for(lambda: state(rows["noMatches"], Atspi.StateType.SHOWING))
    assert not state(rows["emptyCatalog"], Atspi.StateType.SHOWING)
    assert rows["noMatches"].get_name() == "没有匹配的实例，请更换关键词" and not items()
    assert query.set_text_contents("雪原")
    target = wait_for(lambda: items().get("instances/51"))
    assert target.get_name() == "雪原" and state(target, Atspi.StateType.SELECTABLE)
    assert target.do_action(0)
    wait_for(lambda: state(rows["chosen"], Atspi.StateType.SHOWING))
    assert rows["chosen"].get_name() == "雪原" and not items()
    assert rows["playLocal"].do_action(0)
    wait_for(lambda: rows["ready"].get_name() == "请求已发")
    # Dismissing the toast leaves the launch record available in the inbox.
    close = rows["dismissNotice"]
    wait_for(lambda: state(close, Atspi.StateType.SHOWING))
    assert close.do_action(0)
    wait_for(lambda: not state(close, Atspi.StateType.SHOWING))
    assert not state(close, Atspi.StateType.FOCUSABLE) and not close.do_action(0)
    assert rows["library"].do_action(0)
    target = wait_for(lambda: items().get("instances/51"))
    assert state(target, Atspi.StateType.SELECTED)
    # Only paint is shortened. The same accessible object must expose the
    # complete refreshed name, including a suffix far outside the viewport.
    label = "Fabric " + "W" * 4000 + " 版本 42"
    source.write_text(f"lemon-instances-v1\ninstance 雪原\nlabel {label}\n", encoding="utf8")
    assert rows["refresh"].do_action(0)
    wait_for(lambda: target.get_name() == "雪原    /    " + label)
    assert state(target, Atspi.StateType.SELECTED)
    # The new first match must not inherit the removed instance's state.
    assert target.grab_focus()
    wait_for(lambda: state(target, Atspi.StateType.FOCUSED))
    source.write_text("lemon-instances-v1\ninstance 雪原新档\n", encoding="utf8")
    assert rows["refresh"].do_action(0)
    replacement = wait_for(lambda: items().get("instances/52"))
    assert replacement.get_name() == "雪原新档" and "instances/51" not in items()
    assert not state(replacement, Atspi.StateType.SELECTED)
    assert not state(replacement, Atspi.StateType.FOCUSED)
    assert rows["home"].do_action(0)
    wait_for(lambda: state(rows["choose"], Atspi.StateType.SHOWING))
    wait_for(lambda: rows["ready"].get_name() == "准备就绪")
    assert not state(rows["playLocal"], Atspi.StateType.FOCUSABLE)
    assert not rows["playLocal"].do_action(0)
    assert rows["notices"].do_action(0)
    wait_for(lambda: state(rows["msg0"], Atspi.StateType.SHOWING))
    assert rows["msg0"].get_name() == "启动请求已发出 · 雪原"
    assert rows["closeInbox"].do_action(0)
    wait_for(lambda: state(rows["choose"], Atspi.StateType.FOCUSABLE))
    assert rows["choose"].do_action(0)
    replacement = wait_for(lambda: items().get("instances/52"))
    source.write_text("lemon-instances-v1\n", encoding="utf8")
    assert rows["refresh"].do_action(0)
    wait_for(lambda: state(rows["emptyCatalog"], Atspi.StateType.SHOWING))
    assert rows["emptyCatalog"].get_name() == "清单为空，添加实例后请刷新" and not items()
    assert not state(rows["noMatches"], Atspi.StateType.SHOWING)
    source.write_text("lemon-instances-v1\ninstance 雪原新档\n", encoding="utf8")
    assert rows["refresh"].do_action(0)
    replacement = wait_for(lambda: items().get("instances/52"))
    assert not state(rows["emptyCatalog"], Atspi.StateType.SHOWING)
    assert rows["identity"].do_action(0)
    wait_for(lambda: not state(replacement, Atspi.StateType.FOCUSABLE))
    assert not replacement.do_action(0)
    print("Fast virtual rows, full labels, selection, replacement focus and modal isolation passed")


def verify_manager(window, rows):
    def contents():
        return [r.get_name() for r in children(window) if r.get_accessible_id().startswith("contents/")]

    field = rows["search"]
    left = field.get_extents(Atspi.CoordType.WINDOW)
    right = rows["saves"].get_extents(Atspi.CoordType.WINDOW)
    assert left.x + left.width < right.x and left.y == right.y
    assert field.set_text_contents("建筑")
    wait_for(lambda: rows["matches"].get_name().endswith("1"))
    assert rows["instances/2"].do_action(0)
    wait_for(lambda: contents() == ["林间车站"])
    assert rows["mods"].do_action(0)
    wait_for(lambda: contents() == ["building-tools.jar"])
    item = next(r for r in children(window) if r.get_accessible_id().startswith("contents/"))
    assert item.grab_focus() and item.do_action(0)
    wait_for(lambda: rows["hint"].get_name().endswith("building-tools.jar"))
    assert rows["shaderpacks"].do_action(0)
    wait_for(lambda: rows["section"].get_name().endswith("0 项") and not contents())
    assert "building-tools.jar" not in rows["hint"].get_name()
    print("AT-SPI Lemon layout, instance filter, selection and empty category passed")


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


def verify_text(rows):
    field = rows["query/field"]
    assert field.get_role() == Atspi.Role.ENTRY and field.is_editable_text()
    wait_for(lambda: field.get_state_set().contains(Atspi.StateType.FOCUSED))

    def verify(value, inserts):
        expected = (f"字符数 {len(value)}", f"插入次数 {inserts}", "提交次数 0")
        wait_for(lambda: tuple(rows[k].get_name() for k in ("size", "fragments", "sent")) == expected)
        assert Atspi.Text.get_text(field, 0, -1) == value
        assert field.get_name() == "输入文字，按回车提交"

    verify("", 0)
    assert field.set_text_contents("蓝🍵")
    verify("蓝🍵", 1)
    assert field.set_text_contents("蓝🍵")  # same committed value, distinct insertion
    verify("蓝🍵", 2)
    assert field.delete_text(1, 2)
    verify("蓝", 2)
    assert field.insert_text(0, "深", 1)
    verify("深蓝", 3)
    print("AT-SPI Flow text value and insertion events passed")


def verify_changed_ranges(query):
    # The matching ends include partial UTF-8 bytes of two different emoji.
    # The edit straddles a block boundary in each direction.
    left, right = "文é🍵/" * 51, "尾" * 85
    before, after = left + "🍵" + right, left + "🌵" + right
    events = []

    def changed(event, data):
        if event.source == query:
            events.append((event.type, event.detail1, event.detail2, event.any_data))

    listener = Atspi.EventListener.new(changed, None)
    assert query.get_character_count() == 0
    assert listener.register("object:text-changed")
    try:
        for value in (before, after, after, left + "🌵🌵" + right, after, ""):
            assert query.set_text_contents(value)
            wait_for(lambda: Atspi.Text.get_text(query, 0, -1) == value)
        insert, delete = "object:text-changed:insert", "object:text-changed:delete"
        wait_for(lambda: (delete, 0, len(after), after) in events)
        assert events == [
            (insert, 0, len(before), before),
            (delete, len(left), 1, "🍵"),
            (insert, len(left), 1, "🌵"),
            (insert, len(left) + 1, 1, "🌵"),
            (delete, len(left) + 1, 1, "🌵"),
            (delete, 0, len(after), after),
        ], events
    finally:
        listener.deregister("object:text-changed")
    print("AT-SPI UTF-8 replacement offsets, payloads and event order passed")


def verify_flow_search(window, rows):
    query = rows["query/field"]
    assert query.is_editable_text()
    assert rows["items/matches"].get_name() == "共 100000 行"
    assert rows["items/chosen"].get_name() == "尚未选择"
    for key in ("items/matches", "items/chosen"):
        assert rows[key].get_role() == Atspi.Role.LABEL
        assert not rows[key].get_state_set().contains(Atspi.StateType.FOCUSABLE)
    assert 5 < len(rows) < 20

    def find(key):
        return next((row for row in children(window) if row and row.get_accessible_id() == key), None)

    assert query.set_text_contents("42")
    wait_for(lambda: rows["items/matches"].get_name() == "匹配 3970 行，共 100000 行")
    item = wait_for(lambda: find("items/rows/42"))
    assert item.get_name() == "绿色 #42"
    assert item.get_attributes()["posinset"] == "1"
    assert item.get_attributes()["setsize"] == "3970"
    assert item.grab_focus() and item.do_action(0)
    wait_for(lambda: rows["items/chosen"].get_name() == "已选第 42 行    绿色 #42")
    assert query.set_text_contents("无匹配项")
    wait_for(lambda: rows["items/matches"].get_name() == "没有匹配项，请尝试其他关键词")
    wait_for(lambda: window.get_child_count() == 3)
    assert rows["items/chosen"].get_name() == "已选第 42 行（不在结果中）    绿色 #42"
    assert query.set_text_contents("蓝")
    wait_for(lambda: rows["items/matches"].get_name() == "匹配 50000 行，共 100000 行")
    third = wait_for(lambda: find("items/rows/5"))
    assert third.get_attributes()["posinset"] == "3"
    assert query.set_text_contents("")
    wait_for(lambda: rows["items/matches"].get_name() == "共 100000 行")
    assert rows["items/chosen"].get_name() == "已选第 42 行    绿色 #42"
    verify_changed_ranges(query)
    print("AT-SPI Flow model search, stable selection and clearing passed")


def verify_flow_file(window, rows):
    query = rows["query/field"]
    assert rows["items/matches"].get_name() == "共 100000 行"
    assert rows["items/rows/1"].get_name() == "首行"
    assert query.set_text_contents("铅笔")
    wait_for(lambda: rows["items/matches"].get_name() == "匹配 2 行，共 100000 行")
    wait_for(lambda: window.get_child_count() == 5)
    results = {r.get_accessible_id(): r for r in children(window)}
    item = results["items/rows/99999"]
    assert item.get_name() == results["items/rows/2"].get_name() == file_label
    assert item.get_attributes()["posinset"] == "2"
    assert item.get_attributes()["setsize"] == "2"
    assert item.grab_focus() and item.do_action(0)
    wait_for(lambda: rows["items/chosen"].get_name() == "已选第 99999 行    " + file_label)
    assert query.set_text_contents("首行")
    wait_for(lambda: rows["items/matches"].get_name() == "匹配 1 行，共 100000 行")
    assert rows["items/chosen"].get_name() == "已选第 99999 行（不在结果中）    " + file_label


def verify_native_file(window, rows):
    query = rows["query"]
    assert rows["matches"].get_name() == "匹配行数 100000"
    assert rows["items/1"].get_name() == "首行"
    assert query.set_text_contents("铅笔")
    wait_for(lambda: rows["matches"].get_name() == "匹配行数 2")
    wait_for(lambda: window.get_child_count() == 6)
    results = {r.get_accessible_id(): r for r in children(window)}
    item = results["items/99999"]
    assert item.get_name() == results["items/2"].get_name() == file_label
    assert item.grab_focus() and item.do_action(0)
    wait_for(lambda: rows["chosen"].get_name() == "已选行号 99999")
    assert query.set_text_contents("首行")
    wait_for(lambda: rows["matches"].get_name() == "匹配行数 1")
    assert rows["chosen"].get_name() == "已选行号 99999"


def verify_search(rows):
    query = rows["query"]
    assert query.get_role() == Atspi.Role.ENTRY
    assert query.get_state_set().contains(Atspi.StateType.EDITABLE)
    assert query.get_state_set().contains(Atspi.StateType.SINGLE_LINE)
    assert query.get_state_set().contains(Atspi.StateType.FOCUSABLE)
    assert query.get_state_set().contains(Atspi.StateType.SELECTABLE_TEXT)
    assert query.is_text() and query.is_editable_text()
    assert not rows["items/2"].is_editable_text()
    assert rows["matches"].get_name() == "匹配行数 100000"
    attrs = rows["items/2"].get_attributes()
    assert attrs["posinset"] == "2" and attrs["setsize"] == "100000"
    assert rows["items/2"].grab_focus()
    wait_for(lambda: rows["items/2"].get_state_set().contains(Atspi.StateType.FOCUSED))
    assert rows["items/2"].do_action(0)
    wait_for(lambda: rows["chosen"].get_name() == "已选行号 2")
    assert query.grab_focus()
    wait_for(lambda: query.get_state_set().contains(Atspi.StateType.FOCUSED))
    events = []

    def on_text(event, data):
        if event.source == query:
            events.append((event.type, event.detail1, event.detail2, event.any_data))

    listener = Atspi.EventListener.new(on_text, None)
    watched = ("object:text-changed", "object:text-caret-moved", "object:text-selection-changed")
    for kind in watched:
        assert listener.register(kind)
    try:
        assert query.get_character_count() == 0 and Atspi.Text.get_text(query, 0, -1) == ""
        assert query.set_text_contents("浅蓝")
        wait_for(lambda: rows["matches"].get_name() == "匹配行数 25000")
        assert query.get_name() == "输入关键词筛选"
        assert query.get_character_count() == 2 and query.get_caret_offset() == 2
        assert Atspi.Text.get_text(query, 0, -1) == "浅蓝" and Atspi.Text.get_text(query, 1, 2) == "蓝"
        assert query.insert_text(1, "🍵茶", 1)
        wait_for(lambda: rows["matches"].get_name() == "匹配行数 0")
        assert Atspi.Text.get_text(query, 0, -1) == "浅🍵蓝"
        assert query.get_character_at_offset(1) == ord("🍵")
        char = query.get_string_at_offset(1, Atspi.TextGranularity.CHAR)
        assert (char.content, char.start_offset, char.end_offset) == ("🍵", 1, 2)
        line = query.get_string_at_offset(1, Atspi.TextGranularity.LINE)
        assert (line.content, line.start_offset, line.end_offset) == ("浅🍵蓝", 0, 3)
        assert query.set_caret_offset(1)
        assert query.get_caret_offset() == 1 and not query.set_caret_offset(4)
        assert query.add_selection(0, 2) and not query.add_selection(1, 3)
        assert query.get_n_selections() == 1
        selected = Atspi.Text.get_selection(query, 0)
        assert (selected.start_offset, selected.end_offset) == (0, 2)
        assert query.set_selection(0, 1, 3)
        selected = Atspi.Text.get_selection(query, 0)
        assert (selected.start_offset, selected.end_offset) == (1, 3)
        assert query.remove_selection(0) and query.get_n_selections() == 0
        assert not query.set_text_contents("bad\nline")
        assert not query.delete_text(-1, 1) and not query.delete_text(2, 1)
        assert not query.insert_text(4, "x", 1)
        assert Atspi.Text.get_text(query, 0, -1) == "浅🍵蓝"
        assert query.delete_text(1, 2)
        wait_for(lambda: Atspi.Text.get_text(query, 0, -1) == "浅蓝")
        assert query.set_text_contents("蓝")
        wait_for(lambda: rows["matches"].get_name() == "匹配行数 50000")
        assert query.set_text_contents("")
        wait_for(lambda: rows["matches"].get_name() == "匹配行数 100000")
        wait_for(lambda: ("object:text-changed:delete", 0, 1, "蓝") in events)
        assert [e for e in events if e[0].startswith("object:text-changed")] == [
            ("object:text-changed:insert", 0, 2, "浅蓝"),
            ("object:text-changed:insert", 1, 1, "🍵"),
            ("object:text-changed:delete", 1, 1, "🍵"),
            ("object:text-changed:delete", 0, 1, "浅"),
            ("object:text-changed:delete", 0, 1, "蓝"),
        ], events
        assert any(e[0] == "object:text-caret-moved" and e[1] == 1 for e in events)
        assert any(e[0] == "object:text-selection-changed" for e in events)
    finally:
        for kind in watched:
            listener.deregister(kind)
    verify_changed_ranges(query)
    print("AT-SPI text editing, events, filtering, list selection and focus return passed")


is_list = sys.argv[2:3] == ["--list"]
is_text = sys.argv[2:3] == ["--text"]
overflow = sys.argv[2:3] == ["--search-overflow"]
collision = sys.argv[2:3] == ["--search-collision"]
is_file = overflow or collision or sys.argv[2:3] == ["--search-file"]
is_search = Path(sys.argv[1]).name == "search_list"
is_fast = Path(sys.argv[1]).name == "tessel-fast"
is_manager = Path(sys.argv[1]).name == "lemon_manager"
is_fast_catalog = is_fast and sys.argv[-1] == "--test-catalog"
is_flow_search = not is_search and (is_file or sys.argv[2:3] == ["--search"])
if is_file:
    tmp = tempfile.TemporaryDirectory()
    source = Path(tmp.name) / "items.txt"
    file_label = "蓝色铅笔/" + "资料目录/" * 80 + "说明🍵.md"
    # An oversized first snapshot must not prevent opening the window,
    # filtering through the accessible editor or selecting a duplicate.
    third = "&" * (3 * 1024 * 1024) if overflow else "其他"
    source.write_bytes(("\ufeff首行\r\n" + file_label + "\r\n" + third + "\n" +
                        "其他\n"*99995 + file_label + "\n尾行").encode())
    tape = Path(tmp.name) / "selection.tape"
    args = (["--record", tape, sys.argv[3], source] if is_search else
            ["--search", sys.argv[3], source, "--record", tape])
    process = subprocess.Popen([sys.argv[1], *args], stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE if overflow or collision else None)
elif is_fast_catalog:
    tmp = tempfile.TemporaryDirectory()
    source = Path(tmp.name) / "instances.txt"
    source.write_text("lemon-instances-v1\n" + "".join(f"instance item {i}\n" for i in range(50))
                      + "instance 雪原\n", encoding="utf8")
    process = subprocess.Popen([*sys.argv[1:-1], "--size", "850", "570", "--go", "Library",
                                "--catalog", "catalog", source])
else:
    process = subprocess.Popen(sys.argv[1:])
try:
    app = wait_for(find_app)
    title = "Flow Search" if is_flow_search else "Search" if is_search else "List" if is_list else "Text" if is_text else "Panels"
    assert app.get_name() == ("CocktailLemon" if is_fast else "Lemon | 版本管理" if is_manager else f"Tessel {title}")
    window = app.get_child_at_index(0)
    rows = {r.get_accessible_id(): r for r in children(window)}
    print("AT-SPI:", {key: r.get_name()[:60] for key, r in rows.items()}, flush=True)
    if is_file:
        if is_search:
            verify_native_file(window, rows)
        else:
            verify_flow_file(window, rows)
        assert not tape.exists()
        if collision:
            # A different writer acquires the path while the window is open.
            tape.write_bytes(b"other session")
    elif is_fast_catalog:
        verify_fast_catalog(window, rows, source)
    elif is_fast:
        verify_fast(rows)
    elif is_manager:
        verify_manager(window, rows)
    elif is_flow_search:
        verify_flow_search(window, rows)
    elif is_search:
        verify_search(rows)
    elif is_text:
        verify_text(rows)
    elif is_list:
        verify_list(rows)
    else:
        verify_panels(rows)
finally:
    if process.poll() is None:
        process.terminate()
    output, error = process.communicate(timeout=5)
    if is_fast_catalog:
        tmp.cleanup()
if is_file:
    with tmp:
        assert not list(tape.parent.glob(".tessel-*.tmp"))
        if overflow:
            assert process.returncode > 0 and b"recording field too large" in error, (process.returncode, error)
            assert not output and not tape.exists()
            print("AT-SPI search and selection after recording overflow passed")
        elif collision:
            assert process.returncode > 0 and b"new path" in error, (process.returncode, error)
            assert not output and tape.read_bytes() == b"other session"
            print("AT-SPI recording path collision passed")
        elif is_search:
            assert process.returncode == 0 and not output, (process.returncode, output)
            svg = subprocess.check_output([sys.argv[1], "--replay", tape, source], timeout=10)
            assert b"99999" in svg and "首行".encode() in svg
            print("AT-SPI native file search, retained selection and replay passed")
        else:
            assert process.returncode == 0 and output == f"99999\t{file_label}\n".encode(), (process.returncode, output)
            replay = subprocess.check_output([sys.argv[1], "--search-replay", tape, source], timeout=10)
            assert replay == output, replay
            print("AT-SPI file search, duplicate labels, retained selection and replay passed")
