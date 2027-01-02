#include "native_test.hpp"
#include <tessel/paint.hpp>
#include "renderer.hpp"
#include <cstdlib>
#include <iostream>
#include <string_view>

using namespace tessel;
namespace {
void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}
void push(Uint32 type, float x=0, SDL_Keycode key=0, bool repeat=false, SDL_Keymod mods=0) {
    SDL_Event event{};
    event.type = type;
    if (type == SDL_EVENT_KEY_DOWN) {
        event.key.key = key;
        event.key.repeat = repeat;
        event.key.mod = mods;
    } else if (type == SDL_EVENT_MOUSE_BUTTON_DOWN || type == SDL_EVENT_MOUSE_BUTTON_UP) {
        event.button.button = SDL_BUTTON_LEFT;
        event.button.x = x;
        event.button.y = 80;
    }
    require(SDL_PushEvent(&event),SDL_GetError());
}
struct Test {
    int step = 0, ink = 0;
    std::uint64_t frame = 0;
};
struct TextTest {
    Graph g;
    Column ui{g,{0,0}};
    TextField query=ui.textField("search","搜索");
    Counter submit=g.counter("submit");
    Fold<std::int64_t,std::int64_t> selected=g.fold<std::int64_t>(
        "selected",std::int64_t{-1},[](auto,auto key){return key;});
    int step=0;
    int dragEnd=0, dragFirst=0;
    TextTest() {
        g.wire(query.submit,submit.inc);
        auto list=ui.virtualList("results",2,[](std::int64_t i){return std::to_string(i);});
        ui.bindSearch(query.value,list.activate);
        g.wire(list.activate,selected.in);
        g.wire(g.source<std::int64_t>("first",0),list.first);
    }
};
void sendText(const char* bytes,bool composing=false) {
    SDL_Event e{};
    e.type=composing ? SDL_EVENT_TEXT_EDITING : SDL_EVENT_TEXT_INPUT;
    if (composing) {
        e.edit.text=bytes;
        e.edit.start=2;
        e.edit.length=1;
    } else e.text.text=bytes;
    require(SDL_PushEvent(&e),SDL_GetError());
}
void pointer(Uint32 type,float x,float y) {
    SDL_Event e{};
    e.type=type;
    if (type==SDL_EVENT_MOUSE_MOTION) {
        e.motion.x=x;
        e.motion.y=y;
        e.motion.state=SDL_BUTTON_LMASK;
    } else {
        e.button.button=SDL_BUTTON_LEFT;
        e.button.x=x;
        e.button.y=y;
    }
    require(SDL_PushEvent(&e),SDL_GetError());
}
bool textProbe(Frame,const Snapshot& view,void* ptr) {
#ifdef __APPLE__
    constexpr auto shortcut=SDL_KMOD_LGUI;
    constexpr auto other=SDL_KMOD_LCTRL;
    constexpr auto segment=SDL_KMOD_LALT;
#else
    constexpr auto shortcut=SDL_KMOD_LCTRL;
    constexpr auto other=SDL_KMOD_LGUI;
    constexpr auto segment=SDL_KMOD_LCTRL;
#endif
    auto& t=*static_cast<TextTest*>(ptr);
    auto& row=view.rows.at(0);
    auto windows=SDL_GetWindows(nullptr);
    auto win=windows ? windows[0] : nullptr;
    SDL_free(windows);
    require(win,"missing input window");
    switch (t.step) {
    case 0: {
        auto requested=std::getenv(SDL_HINT_IME_IMPLEMENTED_UI);
        auto hint=SDL_GetHint(SDL_HINT_IME_IMPLEMENTED_UI);
        require(hint && std::string_view(hint)==(requested ? requested : "composition"),
                "wrong IME composition mode");
        require(!SDL_TextInputActive(win),"IME active without a focused field");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_TAB);
        break;
    }
    case 1:
        if (!row.focused) return false;
        require(SDL_TextInputActive(win),"focusing the field did not start text input");
        sendText("lan",true);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_F,false,shortcut);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_RETURN);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_SPACE);
        break;
    case 2: {
        if (row.editor->preedit.empty()) return false;
        require(row.text.empty() && row.editor->preedit=="lan" && t.g.read(t.submit.value)==0,"premature IME commit");
        SDL_Rect area{};
        int cursor=0;
        require(SDL_GetTextInputArea(win,&area,&cursor) && area.h==42 && cursor>10,"missing IME area");
        sendText("",true);
        sendText("蓝色");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_LEFT);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_BACKSPACE);
        sendText("浅蓝");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_RETURN);
        break;
    }
    case 3:
        if (row.text.empty()) return false;
        require(t.g.read(t.query.value)=="浅蓝色" && row.editor->caret==2 && t.g.read(t.submit.value)==1,
                "committed UTF-8 or keyboard editing failed");
        sendText("ni",true);
        break;
    case 4:
        if (row.editor->preedit.empty()) return false;
        require(row.editor->preedit=="ni" && row.text=="浅蓝色","unexpected second composition");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_LEFT,false,segment|SDL_KMOD_LSHIFT);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_Z,false,shortcut);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_BACKSPACE);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_ESCAPE);
        break;
    case 5:
        if (!row.editor->preedit.empty()) return false;
        require(row.focused && row.text=="浅蓝色" && row.editor->anchor==2 &&
                row.editor->caret==2 && t.g.read(t.submit.value)==1,
                "cancelling preedit changed the committed value");
        sendText("hao",true);
        break;
    case 6:
        if (row.editor->preedit.empty()) return false;
        push(SDL_EVENT_KEY_DOWN,0,SDLK_TAB);
        sendText("ignored");
        break;
    case 7:
        if (row.focused) return false;
        require(!SDL_TextInputActive(win) && row.editor->preedit.empty() &&
                row.text=="浅蓝色" && view.rows[1].focused,"IME focus leak");
        // Return to the field and type in the same event batch. AltGr+A
        // can arrive as Ctrl+Alt+A followed by the actual text input.
        push(SDL_EVENT_KEY_DOWN,0,SDLK_DOWN);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_UP);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_UP);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_A,false,SDL_KMOD_LCTRL|SDL_KMOD_RALT);
        sendText("ą");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_A,false,shortcut|SDL_KMOD_MODE);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_A,false,shortcut|SDL_KMOD_SHIFT);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_A,false,other);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_A,true,shortcut);
        break;
    case 8:
        if (!row.focused) return false;
        require(SDL_TextInputActive(win) && row.text=="浅蓝ą色","AltGr replaced the query after refocus");
        require(row.editor->anchor==3 && row.editor->caret==3,
                "unrelated shortcut selected the query after refocus");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_DOWN);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_UP);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_A,false,shortcut|SDL_KMOD_CAPS);
        sendText("中国");
        break;
    case 9:
        if (row.text=="浅蓝ą色") return false;
        require(row.focused && SDL_TextInputActive(win) && row.text=="中国" &&
                row.editor->anchor==2 && row.editor->caret==2 && t.g.read(t.submit.value)==1,
                "select all and replace failed after refocus");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_DOWN);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_END);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_F,false,SDL_KMOD_LCTRL|SDL_KMOD_RALT);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_F,false,shortcut|SDL_KMOD_MODE);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_F,false,shortcut|SDL_KMOD_SHIFT);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_F,false,other);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_F,true,shortcut);
        sendText("ignored");
        break;
    case 10:
        require(view.rows.at(2).focused && row.text=="中国" && !SDL_TextInputActive(win),
                "modified or repeated Find stole list focus");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_F,false,shortcut|SDL_KMOD_CAPS);
        break;
    case 11:
        require(row.focused && SDL_TextInputActive(win) && row.text=="中国" &&
                row.editor->anchor==0 && row.editor->caret==2,"Find did not select the query");
        sendText("🍵");
        break;
    case 12:
        require(row.focused && row.text=="🍵" && row.editor->caret==1 && t.g.read(t.submit.value)==1,
                "replacing the search query triggered submit or lost text");
        sendText("中文");
        break;
    case 13:
        require(row.text=="🍵中文","missing text before drag");
        pointer(SDL_EVENT_MOUSE_BUTTON_DOWN,10,20);
        pointer(SDL_EVENT_MOUSE_MOTION,280,80);
        break;
    case 14:
        require(t.ui.captured() && row.focused && row.editor->anchor==0 && row.editor->caret==3,
                "drag over the results lost the field selection");
        pointer(SDL_EVENT_MOUSE_BUTTON_UP,280,80);
        sendText("新");
        break;
    case 15:
        require(!t.ui.captured() && row.focused && row.text=="新" && row.editor->caret==1,
                "releasing over the list lost the replacement");
        pointer(SDL_EVENT_MOUSE_BUTTON_DOWN,280,20);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_ESCAPE);
        pointer(SDL_EVENT_MOUSE_BUTTON_UP,10,20);
        break;
    case 16:
        require(!t.ui.captured() && row.editor->anchor==1 && row.editor->caret==1,
                "release after Escape changed the caret");
        sendText("中文滚动选择测试/1234567890/abcdefghijklmnopqrstuvwxyz/1234567890/中文滚动选择测试");
        break;
    case 17:
        t.dragEnd=row.editor->caret;
        pointer(SDL_EVENT_MOUSE_BUTTON_DOWN,315,20);
        pointer(SDL_EVENT_MOUSE_MOTION,1,80);
        break;
    case 18:
        t.dragFirst=row.editor->caret;
        require(t.ui.captured() && row.editor->anchor==t.dragEnd &&
                t.dragFirst>0 && t.dragFirst<t.dragEnd,"missing clipped selection");
        // No more motion. The native wait must wake at the edge deadline.
        break;
    case 19:
        require(t.ui.captured() && row.editor->anchor==t.dragEnd,"lost stationary drag");
        if (row.editor->caret==t.dragFirst) return false;
        require(row.editor->caret==t.dragFirst-1,"skipped the adjacent scalar");
        pointer(SDL_EVENT_MOUSE_BUTTON_UP,1,80);
        break;
    case 20:
        require(!t.ui.captured() && row.editor->anchor==t.dragEnd &&
                row.editor->caret==t.dragFirst-1,"release changed the scrolled selection");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_Z,false,shortcut|SDL_KMOD_RALT);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_Z,false,shortcut|SDL_KMOD_MODE);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_Z,false,other);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_Z,true,shortcut);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_Z,false,shortcut);
        break;
    case 21:
        require(row.text=="新" && row.editor->anchor==1 && row.editor->caret==1,
                "Undo failed or a modified shortcut consumed history");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_Z,false,shortcut|SDL_KMOD_LSHIFT);
        break;
    case 22:
        require(row.editor->anchor==t.dragEnd && row.editor->caret==t.dragEnd,
                "Shift+Z shortcut did not restore the insertion");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_Z,false,shortcut);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_Y,false,shortcut);
        break;
    case 23:
#ifdef __APPLE__
        require(row.text=="新","Command+Y unexpectedly redid the insertion");
#else
        require(row.editor->caret==t.dragEnd,"Ctrl+Y failed to redo in the same batch");
#endif
        push(SDL_EVENT_KEY_DOWN,0,SDLK_A,false,shortcut);
        sendText("文档/a🍵.md");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_LEFT,false,segment|SDL_KMOD_CAPS);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_LEFT,true,segment);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_RIGHT,false,segment|SDL_KMOD_LSHIFT);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_LEFT,false,SDL_KMOD_LCTRL|SDL_KMOD_RALT);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_RIGHT,false,segment|SDL_KMOD_MODE);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_LEFT,false,other);
        break;
    case 24:
        require(row.focused && row.text=="文档/a🍵.md" && row.editor->anchor==3 && row.editor->caret==5,
                "segment navigation lost the pasted path or misread modifiers");
        sendText("报告");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_LEFT,false,segment);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_RIGHT,false,SDL_KMOD_LSHIFT);
        break;
    case 25:
        require(row.text=="文档/报告.md" && row.editor->anchor==3 && row.editor->caret==4,
                "single-scalar movement changed after segment replacement");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_DOWN);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_RIGHT,false,segment);
        break;
    case 26:
        require(view.rows[1].focused && row.editor->anchor==3 && row.editor->caret==4,
                "segment movement reached an unfocused field");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_F,false,shortcut);
        break;
    case 27:
        if (!row.focused) return false;
        sendText("雪原");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_DOWN);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_END);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_RETURN);
        break;
    case 28:
        if (t.ui.pending()) return false;
        require(view.rows[2].focused && t.g.read(t.selected.value)==1 && row.text=="雪原",
                "End did not reach the pending search results");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_F,false,shortcut);
        break;
    case 29:
        if (!row.focused) return false;
        sendText("高山");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_DOWN);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_END);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_HOME);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_RETURN);
        break;
    case 30:
        if (t.ui.pending()) return false;
        require(view.rows[1].focused && t.g.read(t.selected.value)==0 && row.editor->caret==2 && row.text=="高山",
                "Home edited the field instead of navigating pending results");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_F,false,shortcut);
        sendText("雪🍵山");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_HOME);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_RIGHT);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_END,false,SDL_KMOD_LSHIFT);
        break;
    case 31:
        require(row.focused && row.text=="雪🍵山" && row.editor->anchor==1 && row.editor->caret==3,
                "Shift+End did not extend the search selection");
        sendText("yuan",true);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_DOWN);
        break;
    case 32:
        require(row.focused && row.text=="雪🍵山" && row.editor->preedit=="yuan",
                "preedit moved focus to a result");
        sendText("原");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_HOME,false,SDL_KMOD_LSHIFT);
        break;
    case 33:
        require(row.focused && row.text=="雪原" && row.editor->preedit.empty() &&
                row.editor->anchor==2 && row.editor->caret==0 && t.g.read(t.selected.value)==0,
                "IME replacement or Shift+Home lost the search selection");
        ++t.step;
        return true;
    }
    ++t.step;
    return false;
}
struct FilterTest {
    Graph g;
    Column ui{g,{0,0}};
    ValueOut<std::string> query = g.source("query",std::string{});
    Fold<std::int64_t,std::int64_t> selected = g.fold<std::int64_t>("key",std::int64_t{-1},[](auto,auto key){return key;});
    int step=0;
    FilterTest() {
        ListModel all({{8,"红色"},{42,"浅蓝"},{2,"深蓝"}});
        auto results=g.map<std::string,ListModel>("results",[all](const std::string& text){
            return all.filter([&](const ListItem& item){return item.label.find(text)!=std::string::npos;});
        });
        auto list=ui.keyedList("colors",{50});
        g.wire(query,results.in);
        g.wire(results.out,list.items);
        g.wire(g.source<std::int64_t>("offset",0),list.first);
        g.wire(list.activate,selected.in);
    }
};
bool filterProbe(Frame,const Snapshot& view,void* ptr) {
    auto& t=*static_cast<FilterTest*>(ptr);
    switch (t.step) {
    case 0:
        require(view.rows.size()==3,"missing unfiltered rows");
        push(SDL_EVENT_MOUSE_BUTTON_DOWN,50);
        break;
    case 1:
        if (!view.rows.at(1).pressed) return false;
        t.g.set(t.query,std::string("蓝"));
        break;
    case 2:
        require(view.rows.size()==2 && view.rows[0].pressed && view.rows[0].focused &&
                view.rows[0].key=="colors/42","lost captured item after filter");
        push(SDL_EVENT_MOUSE_BUTTON_UP,50);
        break;
    case 3:
        if (view.rows[0].pressed) return false;
        require(t.g.read(t.selected.value)==-1,"release activated a different item");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_RETURN);
        break;
    case 4:
        if (t.g.read(t.selected.value)==-1) return false;
        require(t.g.read(t.selected.value)==42,"keyboard activated a different item");
        return true;
    }
    ++t.step;
    return false;
}
bool probe(Frame f, const Snapshot& view, void* ptr) {
    auto& t = *static_cast<Test*>(ptr);
    const auto& value = view.rows.at(0).text;
    auto& button = view.rows.at(1);
    switch (t.step) {
    case 0:
        std::cout << f.backend() << std::endl;
        require(value == "0","bad initial value");
        probeInk(f.raw,{10,10,100,40},&t.ink);
        // Desktop SDL may deliver both raw touch and the corresponding mouse
        // click. Only the mouse path should increment the counter here.
        for (auto type : {SDL_EVENT_FINGER_DOWN,SDL_EVENT_FINGER_UP}) {
            SDL_Event event{};
            event.type=type;
            event.tfinger.touchID=42;
            event.tfinger.fingerID=1;
            event.tfinger.x=50.f/view.width;
            event.tfinger.y=80.f/view.height;
            require(SDL_PushEvent(&event),SDL_GetError());
        }
        push(SDL_EVENT_MOUSE_BUTTON_DOWN,50);
        push(SDL_EVENT_MOUSE_BUTTON_UP,500);
        push(SDL_EVENT_MOUSE_BUTTON_DOWN,50);
        push(SDL_EVENT_MOUSE_BUTTON_UP,50);
        break;
    case 1:
        if (value == "0") return false;
        require(t.ink > 10 && value == "1","pointer or glyph failure");
        push(SDL_EVENT_WINDOW_FOCUS_LOST);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_TAB);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_RETURN);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_SPACE,true);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_SPACE);
        break;
    case 2:
        if (value == "1") return false;
        require(value == "3" && button.focused,"keyboard failure");
        // The window already painted this snapshot. Submit it to an independent
        // offscreen target, then request another native presentation.
        require(svg(view).find(">3</text>") != std::string::npos,"offscreen count mismatch");
        t.frame = view.frame;
        push(SDL_EVENT_WINDOW_EXPOSED);
        break;
    case 3: {
        require(value == "3" && t.frame == view.frame,"exposure replayed input");
        int count=0;
        auto windows = SDL_GetWindows(&count);
        auto window = count==1 ? windows[0] : nullptr;
        SDL_free(windows);
        require(window && SDL_SetWindowSize(window,400,200) && SDL_SyncWindow(window),"resize failed");
        break;
    }
    case 4:
        if (view.width != 400) return false;
        require(button.bounds.w == 380 && value == "3","layout mismatch");
        probeInk(f.raw,{330,70,30,20},&t.ink);
        push(SDL_EVENT_MOUSE_BUTTON_DOWN,355);
        push(SDL_EVENT_MOUSE_BUTTON_UP,355);
        break;
    case 5:
        if (value == "3") return false;
        require(t.ink == 600 && value == "4","resized paint or hit mismatch");
        push(SDL_EVENT_MOUSE_BUTTON_DOWN,50);
        push(SDL_EVENT_MOUSE_BUTTON_UP,50);
        break;
    case 6:
        if (value == "4") return false;
        require(value == "42","live graph rewire failed");
        require(view.rows.at(2).key=="list/0","bad initial list viewport");
        {
            SDL_Event wheel{};
            wheel.type = SDL_EVENT_MOUSE_WHEEL;
            wheel.wheel.y = -3;
            wheel.wheel.mouse_x = 100;
            wheel.wheel.mouse_y = 130;
            require(SDL_PushEvent(&wheel),SDL_GetError());
        }
        break;
    case 7:
        if (view.rows.at(2).key=="list/0") return false;
        require(view.rows.at(2).key=="list/3","wheel did not reach the list");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_TAB);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_RETURN);
        break;
    case 8:
        if (!view.rows.at(2).focused) return false;
        push(SDL_EVENT_KEY_DOWN,0,SDLK_PAGEDOWN);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_DOWN);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_DOWN,true);
        break;
    case 9:
        if (view.rows.at(2).key=="list/3") return false;
        require(view.rows.at(3).key=="list/7" && view.rows[3].focused,"page or repeat navigation failed");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_HOME);
        break;
    case 10:
        if (view.rows.at(2).key!="list/0") return false;
        require(view.rows[2].focused,"lost list focus on Home");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_END);
        break;
    case 11:
        if (view.rows.at(2).key=="list/0") return false;
        require(view.rows.at(3).key=="list/999999" && view.rows[3].focused,"lost list focus on End");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_PAGEUP);
        push(SDL_EVENT_KEY_DOWN,0,SDLK_UP);
        break;
    case 12:
        if (view.rows.at(2).key=="list/999998") return false;
        require(view.rows.at(2).key=="list/999996" && view.rows[2].focused,"Page Up navigation failed");
        push(SDL_EVENT_KEY_DOWN,0,SDLK_RETURN);
        t.frame=view.frame;
        break;
    case 13:
        if (view.frame==t.frame) return false;
        ++t.step;
        return true;
    }
    ++t.step;
    return false;
}
}
int main(int argc,char** argv) try {
    if (argc != 2) return 2;
    Graph g;
    Column ui(g,{10,10});
    auto count = g.counter("count");
    auto number = ui.number("total","计数",{40,22});
    auto plus = ui.button("plus","点击 +1");
    g.wire(plus.activate,count.inc);
    auto wire = g.wire(count.value,number.value);
    auto replacement = g.source<std::int64_t>("replacement",42);
    auto swap = g.effect<Unit>("swap",[&](Unit){
        if (g.read(count.value)==5) ui.edit([&]{
            g.disconnect(wire);
            g.wire(replacement,number.value);
        });
    });
    g.wire(plus.activate,swap);
    auto list = ui.virtualList("list",1'000'000,[](std::int64_t n){ return std::to_string(n); });
    auto offset = g.fold<std::int64_t>("offset",std::int64_t{0},std::plus<std::int64_t>{});
    auto selected = g.fold<std::int64_t>("selected",std::int64_t{-1},[](auto, auto n){return n;});
    g.wire(list.scroll,offset.in);
    g.wire(offset.value,list.first);
    g.wire(list.activate,selected.in);
    Test test;
    detail::runProbed("Graph smoke",320,160,argv[1],ui,probe,&test);
    require(test.step==14 && g.read(count.value)==5 && g.read(selected.value)==999996,"incomplete graph smoke test");
    FilterTest filter;
    detail::runProbed("List filtering",320,160,argv[1],filter.ui,filterProbe,&filter);
    require(filter.step==4 && filter.g.read(filter.selected.value)==42,"incomplete list filtering test");
    TextTest text;
    detail::runProbed("Text input",320,160,argv[1],text.ui,textProbe,&text);
    return text.step==34 ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
