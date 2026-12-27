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
    Test test;
    detail::runProbed("Graph smoke",320,160,argv[1],ui,probe,&test);
    return test.step == 7 && g.read(count.value) == 5 ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
