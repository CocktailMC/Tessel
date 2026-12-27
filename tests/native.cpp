#include "native_test.hpp"
#include <tessel/paint.hpp>
#include "renderer.hpp"
#include <iostream>

using namespace tessel;
namespace {
void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}
void push(Uint32 type, float x=0, SDL_Keycode key=0, bool repeat=false) {
    SDL_Event event{};
    event.type = type;
    if (type == SDL_EVENT_KEY_DOWN) {
        event.key.key = key;
        event.key.repeat = repeat;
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
    require(test.step==9 && g.read(count.value)==5 && g.read(selected.value)==3,"incomplete graph smoke test");
    FilterTest filter;
    detail::runProbed("List filtering",320,160,argv[1],filter.ui,filterProbe,&filter);
    return filter.step==4 && filter.g.read(filter.selected.value)==42 ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
