#pragma once
#include "tessel.h"
#include <exception>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace tessel {
using Rect = ct_rect;
enum class Align { left, center, right };
struct Frame {
    ct_frame* raw;
    int width() const { return ct_width(raw); }
    int height() const { return ct_height(raw); }
    std::string_view backend() const { return ct_backend(raw); }
    void fill(Rect r, uint32_t rgb) { ct_fill(raw,r,rgb); }
    void fill_rounded(Rect r, uint32_t rgb, float radius) { ct_fill_rounded(raw,r,rgb,radius); }
    void text(Rect r, const std::string& s, int px, uint32_t rgb, Align a=Align::left) {
        ct_text(raw,r,s.c_str(),px,rgb,static_cast<int>(a));
    }
    bool button(uint64_t id, Rect r, const std::string& label) {
        return ct_button(raw,id,r,label.c_str()) != 0;
    }
    void quit() { ct_quit(raw); }
};

template<class Draw>
void run(const char* title, int w, int h, const char* font, Draw draw) {
    struct State { Draw& draw; std::exception_ptr error; } state{draw,{}};
    int result = ct_run(title,w,h,font,[](ct_frame* raw, void* data) {
        auto& s = *static_cast<State*>(data);
        try { s.draw(Frame{raw}); }
        catch (...) { s.error=std::current_exception(); ct_quit(raw); }
    },&state);
    if (state.error) std::rethrow_exception(state.error);
    if (result) throw std::runtime_error(ct_error());
}
}
