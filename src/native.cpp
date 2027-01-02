#include <tessel/native.hpp>
#include <tessel/paint.hpp>
#include "window.hpp"
#include "animated.hpp"
#include "access.hpp"
#include "editor.hpp"
#ifdef TESSEL_TESTING
#include "native_test.hpp"
#endif
#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>

namespace tessel {
static detail::Advance metrics(ct_frame* raw) {
    return [raw](int pixels,char32_t before,char32_t cp) {
        return detail::glyphAdvance(raw,pixels,before,cp);
    };
}
static void paintFrame(Frame f,const Snapshot& view,const detail::FieldLayout* focused) {
    struct Native final : Painter {
        Frame frame;
        explicit Native(Frame f) : frame(f) {}
        void rounded(ct_rect r,std::uint32_t color,float radius) override {
            frame.fill_rounded(r,color,radius);
        }
        void text(ct_rect r,const std::string& label,int pixels,std::uint32_t color,bool center) override {
            frame.text(r,label,pixels,color,center ? Align::center : Align::left);
        }
        void singleLine(ct_rect r,const std::string& label,int pixels,std::uint32_t color,bool center) override {
            text(r,detail::fitLine(label,r.w,pixels,metrics(frame.raw)),pixels,color,center);
        }
        void captionLine(ct_rect r,const std::string& label,const LineCaption& caption,int pixels,std::uint32_t color) override {
            text(r,detail::fitCaption(label,caption,r.w,pixels,metrics(frame.raw)),pixels,color,false);
        }
    } target(f);
    detail::paintMeasured(target,view,metrics(f.raw),focused);
}
void paint(Frame f, const Snapshot& view) {
    paintFrame(f,view,nullptr);
}

namespace {
struct NativeClipboard final : TextClipboard {
    std::string readText() override {
        std::unique_ptr<char,decltype(&SDL_free)> bytes(SDL_GetClipboardText(),SDL_free);
        if (!bytes || std::string_view(bytes.get()).size()>pasteLimit) return {};
        return bytes.get();
    }
    bool writeText(const std::string& text) override { return SDL_SetClipboardText(text.c_str()); }
};
struct Client {
    Column& column;
    detail::Animator* animation=nullptr;
#ifdef TESSEL_TESTING
    detail::FrameProbe probe = nullptr;
    void* data = nullptr;
#endif
};
// Resolve one primary finger to the same logical inputs that Column records.
// A vertical list drag owns its original viewport even outside the row.
struct Touch {
    struct Contact {
        SDL_TouchID device;
        SDL_FingerID finger;
        float x,y,anchor;
        std::string list{};
        float pitch=0;
        bool dragging=false;
    };
    std::optional<Contact> active;
    bool mobile=detail::mobileMode();
    static const RowSnapshot* hit(const Snapshot& view,float x,float y) {
        for (auto it=view.rows.rbegin();it!=view.rows.rend();++it) {
            auto b=it->bounds;
            if (it->canFocus() && x>=b.x && y>=b.y && x<b.x+b.w && y<b.y+b.h) return &*it;
        }
        return nullptr;
    }
    void cancel(Column& c) {
        if (!active) return;
        if (c.captured()) c.route({InputKind::Cancel,0,0,false,true});
        c.route({InputKind::Leave});
        active.reset();
    }
    bool route(Column& c,const SDL_TouchFingerEvent& finger,ct_frame* raw) {
        using enum InputKind;
        if (!mobile || finger.touchID==SDL_MOUSE_TOUCHID) return false;
        const bool down=finger.type==SDL_EVENT_FINGER_DOWN;
        const bool up=finger.type==SDL_EVENT_FINGER_UP;
        if (down) {
            if (active || c.captured()) return false;
        } else if (!active || finger.touchID!=active->device || finger.fingerID!=active->finger) return false;
        const auto& view=c.snapshot();
        float x=finger.x*view.width,y=finger.y*view.height;
        if (finger.type==SDL_EVENT_FINGER_CANCELED || !std::isfinite(x) || !std::isfinite(y)) {
            cancel(c);
            return true;
        }
        if (down) {
            active=Contact{finger.touchID,finger.fingerID,x,y,y};
            if (auto row=hit(view,x,y); row && row->position) {
                active->list=row->key.substr(0,row->key.rfind('/')+1);
                active->pitch=std::max(1.f,row->bounds.h);
            }
            detail::TextDrag::route(c,{Down,x,y},metrics(raw),SDL_GetTicks());
            return true;
        }
        auto& t=*active;
        if (!t.dragging && !detail::TextDrag::held(c) && std::hypot(t.x-x,t.y-y)>8) {
            if (std::abs(t.x-x)>std::abs(t.y-y) || !c.captured()) t.list.clear();
            if (c.captured()) c.route({Cancel,0,0,false,true});
            t.dragging=true;
        }
        if (!t.dragging) {
            detail::TextDrag::route(c,{up ? Up : Move,x,y},metrics(raw),SDL_GetTicks());
        } else if (!t.list.empty()) {
            auto row=hit(view,t.x,t.y);
            if (!row || !row->position || !row->key.starts_with(t.list)) t.list.clear();
            else {
                int lines=int(std::clamp((t.anchor-y)/t.pitch,-1024.f,1024.f));
                if (lines) {
                    c.route({Scroll,t.x,t.y,false,false,lines});
                    t.anchor-=lines*t.pitch;
                }
            }
        }
        if (up) {
            active.reset();
            c.route({Leave});
        }
        return true;
    }
};
bool dispatch(Column& c, const SDL_Event& e,SDL_Window* window,ct_frame* raw,Touch& touch) {
    using enum InputKind;
    switch (e.type) {
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_CANCELED:
    case SDL_EVENT_FINGER_UP:
        return touch.route(c,e.tfinger,raw);
    case SDL_EVENT_MOUSE_MOTION:
        if (touch.active || (touch.mobile && e.motion.which==SDL_TOUCH_MOUSEID)) return false;
        detail::TextDrag::route(c,{Move,e.motion.x,e.motion.y},metrics(raw),SDL_GetTicks());
        break;
    case SDL_EVENT_MOUSE_WHEEL: {
        if (touch.active || (touch.mobile && e.wheel.which==SDL_TOUCH_MOUSEID)) return false;
        float delta = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? e.wheel.y : -e.wheel.y;
        if (!std::isfinite(delta) || !delta) return false;
        int lines = int(std::copysign(std::ceil(std::min(1024.f,std::abs(delta))),delta));
        c.route({Scroll,e.wheel.mouse_x,e.wheel.mouse_y,false,false,lines});
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (touch.active || (touch.mobile && e.button.which==SDL_TOUCH_MOUSEID)) return false;
        if (e.button.button != SDL_BUTTON_LEFT) return false;
        detail::TextDrag::route(c,{e.type==SDL_EVENT_MOUSE_BUTTON_DOWN ? Down : Up,
            e.button.x,e.button.y,bool(SDL_GetModState()&SDL_KMOD_SHIFT)},metrics(raw),SDL_GetTicks());
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE: c.route({Leave}); break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_MINIMIZED: touch.cancel(c); c.route({Blur}); break;
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_TEXT_EDITING: {
        if (!c.focusedField()) return false;
        TextEdit edit{EditKind::Insert};
        if (e.type==SDL_EVENT_TEXT_EDITING)
            edit={EditKind::Compose,e.edit.text ? e.edit.text : "",e.edit.start,e.edit.length};
        else if (e.text.text) edit.text=e.text.text;
        // A platform may send control characters. Reject the whole edit without
        // letting malformed input terminate the native loop.
        try { detail::validateText(edit.text); }
        catch (const std::invalid_argument&) { return false; }
        return c.editText(std::move(edit));
    }
    case SDL_EVENT_KEY_DOWN: {
        Input key{Cancel};
        key.shift = (e.key.mod & SDL_KMOD_SHIFT) != 0;
        key.repeat = e.key.repeat;
        switch (e.key.key) {
        case SDLK_TAB: key.kind = Tab; break;
        case SDLK_RETURN: case SDLK_KP_ENTER: key.kind = Enter; break;
        case SDLK_SPACE: key.kind = Space; break;
        case SDLK_ESCAPE:
            if (c.focusedField()) SDL_ClearComposition(window);
            break;
        case SDLK_BACKSPACE: return c.editText({EditKind::Backspace});
        case SDLK_DELETE: return c.editText({EditKind::DeleteForward});
        case SDLK_LEFT: case SDLK_RIGHT: {
#ifdef __APPLE__
            constexpr auto segment=SDL_KMOD_ALT;
#else
            constexpr auto segment=SDL_KMOD_CTRL;
#endif
            auto mods=e.key.mod & (SDL_KMOD_CTRL|SDL_KMOD_GUI|SDL_KMOD_ALT|SDL_KMOD_MODE);
            if ((mods & SDL_KMOD_ALT) && !(mods & ~SDL_KMOD_ALT) && !c.focusedField()) {
                key.kind=e.key.key==SDLK_LEFT ? Back : Forward;
                break;
            }
            if (mods & ~segment) return false; // Includes AltGr and Ctrl+Alt.
            bool left=e.key.key==SDLK_LEFT;
            auto kind=mods ? (left ? EditKind::SegmentLeft : EditKind::SegmentRight)
                           : (left ? EditKind::Left : EditKind::Right);
            return c.editText({kind,{},-1,0,key.shift});
        }
        case SDLK_UP: key.kind=ArrowUp; break;
        case SDLK_DOWN: key.kind=ArrowDown; break;
        case SDLK_PAGEUP: key.kind=PageUp; break;
        case SDLK_PAGEDOWN: key.kind=PageDown; break;
        case SDLK_HOME:
            if (c.focusedField() && !detail::SearchRoutes::enteringList(c))
                return c.editText({EditKind::Home,{},-1,0,key.shift});
            key.kind=ListHome;
            break;
        case SDLK_END:
            if (c.focusedField() && !detail::SearchRoutes::enteringList(c))
                return c.editText({EditKind::End,{},-1,0,key.shift});
            key.kind=ListEnd;
            break;
        case SDLK_A: case SDLK_C: case SDLK_X: case SDLK_V: case SDLK_F:
        case SDLK_Z: case SDLK_Y: {
            // AltGr can arrive as Ctrl+Alt. Selecting all here would cause
            // the following text input to overwrite the entire field.
#ifdef __APPLE__
            constexpr auto shortcut=SDL_KMOD_GUI;
#else
            constexpr auto shortcut=SDL_KMOD_CTRL;
#endif
            auto mods=e.key.mod & (SDL_KMOD_CTRL|SDL_KMOD_GUI|SDL_KMOD_ALT|SDL_KMOD_SHIFT|SDL_KMOD_MODE);
            if (e.key.key==SDLK_Z) mods&=~SDL_KMOD_SHIFT;
            if (key.repeat || !(mods & shortcut) || (mods & ~shortcut)) return false;
            if (e.key.key==SDLK_Z) return c.editText({key.shift ? EditKind::Redo : EditKind::Undo});
            if (e.key.key==SDLK_Y) {
#ifdef __APPLE__
                return false;
#else
                return c.editText({EditKind::Redo});
#endif
            }
            if (e.key.key==SDLK_F) return c.focusSearch();
            if (e.key.key==SDLK_A) return c.editText({EditKind::SelectAll});
            NativeClipboard clipboard;
            return c.clipboard(e.key.key==SDLK_C ? ClipboardAction::Copy :
                               e.key.key==SDLK_X ? ClipboardAction::Cut : ClipboardAction::Paste,clipboard);
        }
        default: return false;
        }
        c.route(key);
        break;
    }
    case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_EXPOSED: break;
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: touch.cancel(c); break;
    default: return false;
    }
    return true;
}
void loop(SDL_Window* win, ct_frame* raw, void* data) {
    auto& client = *static_cast<Client*>(data);
    auto& c = client.column;
    Frame f{raw};
    auto bridge = detail::accessibility(c,win,SDL_GetWindowTitle(win));
    bool redraw = true, animating=false;
    const auto start=SDL_GetTicks();
    auto paintedAt=start;
    auto timer=dynamic_cast<detail::FrameTimer*>(client.animation);
    std::optional<Uint64> deadline;
    bool captured = false;
    Touch touch;
    struct TextSession {
        SDL_Window* window;
        std::uint64_t owner=0;
        ~TextSession() { if (owner) SDL_StopTextInput(window); }
        void sync(const RowSnapshot* row) {
            auto next=row ? row->id : 0;
            if (next==owner) return;
            if (owner) {
                SDL_ClearComposition(window);
                SDL_StopTextInput(window);
                owner=0;
            }
            if (next && !SDL_StartTextInput(window)) throw std::runtime_error(SDL_GetError());
            owner=next;
        }
    } session{win};
    // Logical capture always routes releases to the original target. SDL also
    // auto-captures drags on supported platforms, including outside the window.
    auto syncCapture = [&] {
        bool mouse=!touch.active && c.captured();
        if (captured != mouse) {
            captured = mouse;
            SDL_CaptureMouse(captured);
        }
    };
    for (;;) {
        if (redraw || animating || c.pending()) {
            int w,h;
            if (!SDL_GetWindowSize(win,&w,&h)) throw std::runtime_error(SDL_GetError());
            const auto& view = c.update(w,h,ct_backend(raw));
            syncCapture();
            auto field=c.focusedField();
            session.sync(field);
            std::optional<detail::FieldLayout> measured;
            auto layout=detail::TextDrag::held(c);
            if (field) {
                auto box=field->bounds;
                if (!layout) layout=&measured.emplace(detail::layoutField(*field,metrics(raw)));
                SDL_Rect area{int(box.x),int(box.y),int(box.w),int(box.h)};
                SDL_SetTextInputArea(win,&area,int(layout->x(layout->caret)-box.x));
            }
            detail::beginFrame(raw,w,h);
            if (client.animation) {
                paintedAt=SDL_GetTicks();
                animating=client.animation->draw(f,view,paintedAt-start);
                if (timer) {
                    auto wait=timer->schedule(paintedAt-start);
                    deadline.reset();
                    if (wait>0) deadline=paintedAt+wait;
                }
            } else paintFrame(f,view,layout);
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
        int dragWait=detail::TextDrag::wait(c,SDL_GetTicks());
        int timeout=dragWait;
        if (c.pending()) timeout=0;
        else if (bridge || c.graph().runningTasks()) timeout=timeout<0 ? 16 : std::min(timeout,16);
        if (animating) {
            auto wait=16-int(std::min<Uint64>(16,SDL_GetTicks()-paintedAt));
            timeout=timeout<0 ? wait : std::min(wait,timeout);
        }
        if (deadline) {
            auto now=SDL_GetTicks();
            int wait=*deadline>now ? int(*deadline-now) : 0;
            timeout=timeout<0 ? wait : std::min(timeout,wait);
        }
        bool ready=timeout<0 ? SDL_WaitEvent(&e) :
                   timeout==0 ? SDL_PollEvent(&e) : SDL_WaitEventTimeout(&e,timeout);
        if (deadline && SDL_GetTicks()>=*deadline) redraw=true;
        if (!ready && timeout<0) throw std::runtime_error(SDL_GetError());
        // Bound intake so a continuous motion stream cannot starve presentation.
        for (int i=0; ready && i<256; ++i) {
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                touch.cancel(c);
                if (detail::TextDrag::held(c)) c.route({InputKind::Cancel});
                if (c.pending()) c.update(f.width(),f.height(),ct_backend(raw));
                return;
            }
            if (dispatch(c,e,win,raw,touch)) {
                syncCapture();
                session.sync(c.focusedField());
                redraw = true;
            }
            if (i == 255 || !SDL_PollEvent(&e)) break;
        }
        // Give queued releases, focus changes and cancellation priority over
        // an expired timer. A scroll emits a Place edit and wakes update().
        if (dragWait>=0) detail::TextDrag::scroll(c,metrics(raw),SDL_GetTicks());
    }
}
void launch(const char* title,int w,int h,const char* font,Client client) {
    if (detail::runWindow(title,w,h,font,nullptr,&client,loop))
        throw std::runtime_error(ct_error());
}
}
void detail::runAnimated(const char* title,int w,int h,const char* font,Column& c,Animator& player) {
    launch(title,w,h,font,{c,&player});
}
void run(const char* title,int w,int h,const char* font,Column& c) {
    launch(title,w,h,font,{c});
}
#ifdef TESSEL_TESTING
void detail::runProbed(const char* title,int w,int h,const char* font,Column& c,FrameProbe probe,void* data) {
    launch(title,w,h,font,{c,nullptr,probe,data});
}
#endif
}
