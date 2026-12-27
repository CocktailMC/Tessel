#include <tessel/native.hpp>
#include <tessel/paint.hpp>
#include "window.hpp"
#include "access.hpp"
#ifdef TESSEL_TESTING
#include "native_test.hpp"
#endif
#include <algorithm>
#include <cmath>

namespace tessel {
void paint(Frame f, const Snapshot& view) {
    struct Native final : Painter {
        Frame frame;
        explicit Native(Frame f) : frame(f) {}
        void rounded(ct_rect r,std::uint32_t color,float radius) override {
            frame.fill_rounded(r,color,radius);
        }
        void text(ct_rect r,const std::string& label,int pixels,std::uint32_t color,bool center) override {
            frame.text(r,label,pixels,color,center ? Align::center : Align::left);
        }
    } target(f);
    paint(target,view);
}

namespace {
struct Client {
    Column& column;
#ifdef TESSEL_TESTING
    detail::FrameProbe probe = nullptr;
    void* data = nullptr;
#endif
};
bool dispatch(Column& c, const SDL_Event& e) {
    using enum InputKind;
    switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION: c.route({Move,e.motion.x,e.motion.y}); break;
    case SDL_EVENT_MOUSE_WHEEL: {
        float delta = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? e.wheel.y : -e.wheel.y;
        if (!std::isfinite(delta) || !delta) return false;
        int lines = int(std::copysign(std::ceil(std::min(1024.f,std::abs(delta))),delta));
        c.route({Scroll,e.wheel.mouse_x,e.wheel.mouse_y,false,false,lines});
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e.button.button != SDL_BUTTON_LEFT) return false;
        c.route({e.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? Down : Up,e.button.x,e.button.y});
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE: c.route({Leave}); break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_MINIMIZED: c.route({Blur}); break;
    case SDL_EVENT_KEY_DOWN: {
        Input key{Cancel};
        key.shift = (e.key.mod & SDL_KMOD_SHIFT) != 0;
        key.repeat = e.key.repeat;
        switch (e.key.key) {
        case SDLK_TAB: key.kind = Tab; break;
        case SDLK_RETURN: case SDLK_KP_ENTER: key.kind = Enter; break;
        case SDLK_SPACE: key.kind = Space; break;
        case SDLK_ESCAPE: break;
        default: return false;
        }
        c.route(key);
        break;
    }
    case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_EXPOSED:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: break;
    default: return false;
    }
    return true;
}
void loop(SDL_Window* win, ct_frame* raw, void* data) {
    auto& client = *static_cast<Client*>(data);
    auto& c = client.column;
    Frame f{raw};
    auto bridge = detail::accessibility(c,win,SDL_GetWindowTitle(win));
    bool redraw = true;
    bool captured = false;
    // Logical capture always routes releases to the original target. SDL also
    // auto-captures drags on supported platforms, including outside the window.
    auto syncCapture = [&] {
        if (captured != c.captured()) {
            captured = c.captured();
            SDL_CaptureMouse(captured);
        }
    };
    for (;;) {
        if (redraw || c.pending()) {
            int w,h;
            if (!SDL_GetWindowSize(win,&w,&h)) throw std::runtime_error(SDL_GetError());
            const auto& view = c.update(w,h,ct_backend(raw));
            syncCapture();
            detail::beginFrame(raw,w,h);
            paint(f,view);
#ifdef TESSEL_TESTING
            bool stop = client.probe && client.probe(f,view,client.data);
#endif
            detail::presentFrame(raw);
            if (bridge) bridge->publish(view);
#ifdef TESSEL_TESTING
            if (stop) return;
#endif
            redraw = false;
        }
        if (bridge) bridge->process();
        SDL_Event e{};
        if (c.pending()) {
            if (!SDL_PollEvent(&e)) continue;
        } else if (bridge || c.graph().runningTasks()) {
            if (!SDL_WaitEventTimeout(&e,16)) continue;
        } else if (!SDL_WaitEvent(&e)) throw std::runtime_error(SDL_GetError());
        // Bound intake so a continuous motion stream cannot starve presentation.
        for (int i=0; i<256; ++i) {
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                if (c.pending()) c.update(f.width(),f.height(),ct_backend(raw));
                return;
            }
            if (dispatch(c,e)) {
                syncCapture();
                redraw = true;
            }
            if (i == 255 || !SDL_PollEvent(&e)) break;
        }
    }
}
void launch(const char* title,int w,int h,const char* font,Client client) {
    if (detail::runWindow(title,w,h,font,nullptr,&client,loop))
        throw std::runtime_error(ct_error());
}
}
void run(const char* title,int w,int h,const char* font,Column& c) {
    launch(title,w,h,font,{c});
}
#ifdef TESSEL_TESTING
void detail::runProbed(const char* title,int w,int h,const char* font,Column& c,FrameProbe probe,void* data) {
    launch(title,w,h,font,{c,probe,data});
}
#endif
}
