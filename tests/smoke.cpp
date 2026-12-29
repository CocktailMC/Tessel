#include "renderer.hpp"
#include <tessel/tessel.hpp>
#include <SDL3/SDL.h>
#include <cstdio>
#include <string>
int main(int argc,char** argv) {
    if (argc!=2) return 2;
    int clicks=0, ink=0, resizedInk=0;
    bool first=true,checked=false;
    int frames=0,rounded=0;
    size_t initial=0;
    auto imeMode=[]() {
        auto hint=SDL_GetHint(SDL_HINT_IME_IMPLEMENTED_UI);
        return std::string(hint ? hint : "");
    };
    auto initialMode=imeMode();
    tessel::run("Smoke",320,160,argv[1],[&](tessel::Frame f) {
        f.text({8,8,290,48},"Cocktail 中文排版",18,0x102032);
        if (f.button(1,{10,60,140,50},"测试")) ++clicks;
        bool vulkan=f.backend().ends_with("vulkan");
        if (vulkan && !first && frames<12) {
            if (!frames) initial=uploadedGlyphs(f.raw);
            if (!initial || uploadedGlyphs(f.raw)!=initial)
                throw std::runtime_error("Unchanged glyphs were uploaded again");
            f.fill_rounded({180,70,40,40},0x000000,20);
            if (frames==1) probeInk(f.raw,{180,70,40,40},&rounded);
            if (frames==2) {
                if (rounded<1200 || rounded>1320 || partialPixels(f.raw)<20)
                    throw std::runtime_error("Expected antialiased circle");
                checked=true;
            }
            ++frames;
        } else if (vulkan && !first) {
            f.text({180,70,100,40},"新增",20,0x102032);
        }
        if (first) {
            first=false;
            if (imeMode()!=initialMode) throw std::runtime_error("Immediate mode changed IME handling");
            probeInk(f.raw,{8,8,290,48},&ink);
            std::puts(f.backend().data());
            if (vulkan) for (int i=0;i<14;++i) {
                SDL_Event motion{};
                motion.type=SDL_EVENT_MOUSE_MOTION;
                if (!SDL_PushEvent(&motion)) throw std::runtime_error(SDL_GetError());
            }
            for (auto type:{SDL_EVENT_MOUSE_BUTTON_DOWN,SDL_EVENT_MOUSE_BUTTON_UP}) {
                SDL_Event e{};
                e.type=type;
                e.button.button=SDL_BUTTON_LEFT;
                e.button.x=20; e.button.y=80;
                if (!SDL_PushEvent(&e)) throw std::runtime_error(SDL_GetError());
            }
        } else if (clicks && f.width()==320) {
            int count=0;
            auto windows=SDL_GetWindows(&count);
            auto window=count==1 ? windows[0] : nullptr;
            SDL_free(windows);
            if (!window || !SDL_SetWindowSize(window,400,200) || !SDL_SyncWindow(window))
                throw std::runtime_error(SDL_GetError());
        } else if (clicks && f.width()==400) {
            if (vulkan && (!checked || uploadedGlyphs(f.raw)<=initial))
                throw std::runtime_error("Expected incremental atlas upload");
            f.fill({330,10,50,40},0x102032);
            probeInk(f.raw,{335,15,40,30},&resizedInk);
            f.quit();
        }
    });
    return ink>50 && resizedInk==1200 && clicks==1 ? 0 : 1;
}
