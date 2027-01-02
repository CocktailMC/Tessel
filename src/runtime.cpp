#include "font.hpp"
#include "renderer.hpp"
#include "window.hpp"
#include "utf8.hpp"
#include <string>
#include <tessel/layout.hpp>
#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>

namespace {
thread_local std::array<char,512> error{};
void check(bool ok) {
    if (!ok) throw std::runtime_error(SDL_GetError());
}
template<auto release, class T>
auto own(T* value) {
    check(value!=nullptr);
    return std::unique_ptr<T,decltype(release)>(value,release);
}
std::atomic_flag running{};
struct RunGuard {
    RunGuard() {
        if (running.test_and_set()) throw std::runtime_error("Tessel already running");
    }
    ~RunGuard() { running.clear(); }
};
bool visible(ct_rect r) {
    constexpr float limit=1e7f;
    return std::abs(r.x)<limit && std::abs(r.y)<limit &&
           r.w>0 && r.w<limit && r.h>0 && r.h<limit;
}
struct Session {
    Session() {
        check(SDL_Init(SDL_INIT_VIDEO));
        if (!TTF_Init()) {
            std::string reason=SDL_GetError();
            SDL_Quit();
            throw std::runtime_error(reason);
        }
    }
    ~Session() { TTF_Quit(); SDL_Quit(); }
};
#ifdef _WIN32
struct D3DTexture : tessel::Texture {
    std::unique_ptr<SDL_Texture,decltype(&SDL_DestroyTexture)> handle;
    explicit D3DTexture(SDL_Texture* t):handle(own<SDL_DestroyTexture>(t)) {
        w=t->w; h=t->h;
    }
};
struct D3DRenderer : tessel::Renderer {
    std::unique_ptr<SDL_Renderer,decltype(&SDL_DestroyRenderer)> handle;
    explicit D3DRenderer(SDL_Window* window):
        handle(own<SDL_DestroyRenderer>(SDL_CreateRenderer(window,"direct3d11"))) {}
    std::shared_ptr<tessel::Texture> upload(SDL_Surface* s) override {
        return std::make_shared<D3DTexture>(SDL_CreateTextureFromSurface(handle.get(),s));
    }
    void begin(int,int) override {
        check(SDL_SetRenderDrawColor(handle.get(),245,246,242,255));
        check(SDL_RenderClear(handle.get()));
    }
    void fill(ct_rect r,uint32_t rgb,float radius) override { translucent(r,rgb,radius,1.f); }
    void translucent(ct_rect r,uint32_t rgb,float radius,float opacity) override {
        if (radius>0) {
            int width,height;
            check(SDL_GetRenderOutputSize(handle.get(),&width,&height));
            check(SDL_SetRenderDrawBlendMode(handle.get(),SDL_BLENDMODE_BLEND));
            // Direct3D fallback: draw a solid span and fractional edge pixels per row.
            for (int y=std::max(0,int(r.y));y<std::min(height,int(r.y+r.h));++y) {
                float dy=std::max(0.f,std::abs(y+0.5f-r.y-r.h/2)-r.h/2+radius);
                float inset=radius-std::sqrt(std::max(0.f,radius*radius-dy*dy));
                float left=r.x+inset,right=r.x+r.w-inset;
                int lo=int(std::floor(left)),hi=int(std::floor(right));
                auto edge=[&](int x,float coverage) {
                    check(SDL_SetRenderDrawColor(handle.get(),rgb>>16,rgb>>8,rgb,
                        Uint8(255*opacity*std::clamp(coverage,0.f,1.f))));
                    check(SDL_RenderPoint(handle.get(),float(x),float(y)));
                };
                edge(lo,std::min(float(lo+1),right)-left);
                if (hi>lo) edge(hi,right-hi);
                if (hi>lo+1) {
                    check(SDL_SetRenderDrawColor(handle.get(),rgb>>16,rgb>>8,rgb,Uint8(255*opacity)));
                    SDL_FRect span{float(lo+1),float(y),float(hi-lo-1),1};
                    check(SDL_RenderFillRect(handle.get(),&span));
                }
            }
            return;
        }
        check(SDL_SetRenderDrawBlendMode(handle.get(),SDL_BLENDMODE_BLEND));
        SDL_FRect rect{r.x,r.y,r.w,r.h};
        check(SDL_SetRenderDrawColor(handle.get(),rgb>>16,rgb>>8,rgb,Uint8(255*opacity)));
        check(SDL_RenderFillRect(handle.get(),&rect));
    }
    void glyph(ct_rect dst,ct_rect clip,uint32_t rgb,std::shared_ptr<tessel::Texture> t) override {
        auto tex=static_cast<D3DTexture&>(*t).handle.get();
        SDL_Rect area{int(clip.x),int(clip.y),int(clip.w),int(clip.h)};
        SDL_FRect rect{dst.x,dst.y,dst.w,dst.h};
        check(SDL_SetRenderClipRect(handle.get(),&area));
        check(SDL_SetTextureColorMod(tex,rgb>>16,rgb>>8,rgb));
        check(SDL_RenderTexture(handle.get(),tex,nullptr,&rect));
        check(SDL_SetRenderClipRect(handle.get(),nullptr));
    }
    void raster(ct_rect r,SDL_Surface* source,float opacity) override {
        auto tex=own<SDL_DestroyTexture>(SDL_CreateTextureFromSurface(handle.get(),source));
        check(SDL_SetTextureBlendMode(tex.get(),SDL_BLENDMODE_BLEND));
        check(SDL_SetTextureAlphaModFloat(tex.get(),opacity));
        SDL_FRect dst{r.x,r.y,r.w,r.h};
        check(SDL_RenderTexture(handle.get(),tex.get(),nullptr,&dst));
    }
    void present() override { check(SDL_RenderPresent(handle.get())); }
    void probe(SDL_Rect area,int* ink) override {
        auto pixels=own<SDL_DestroySurface>(SDL_RenderReadPixels(handle.get(),&area));
        *ink=0;
        for (int y=0;y<pixels->h;++y) for (int x=0;x<pixels->w;++x) {
            Uint8 r,g,b,a;
            if (SDL_ReadSurfacePixel(pixels.get(),x,y,&r,&g,&b,&a) && r<150) ++*ink;
        }
    }
};
#endif
std::vector<std::string> windowFonts(const char* primary) {
    auto extra=SDL_getenv("TESSEL_FALLBACK_FONTS");
    return tessel::detail::fontPaths(primary,extra ? extra : "");
}
}

struct ct_frame {
    tessel::Renderer* renderer;
    SDL_Window* mobileWindow=nullptr;
    const std::vector<std::string> paths;
    std::string backend;
    std::map<int,tessel::detail::Font> fonts;
    int width=0,height=0;
    float x=-1,y=-1;
    uint64_t active=0;
    bool down=false,up=false,quit=false,failed=false;

    ct_frame(tessel::Renderer* r,const char* file,const char* driver):renderer(r),paths(windowFonts(file)),
        backend(std::string(SDL_GetCurrentVideoDriver())+" / "+driver) {
        font(16);
    }
    tessel::detail::Font& font(int px) {
        return fonts.try_emplace(px,paths,px).first->second;
    }
    template<class F> void protect(F f) noexcept {
        if (failed) return;
        try { f(); }
        catch (const std::exception& ex) {
            failed=true;
            std::snprintf(error.data(),error.size(),"%s",ex.what());
        }
    }
};

int ct_width(ct_frame* f) { return f->width; }
int ct_height(ct_frame* f) { return f->height; }
const char* ct_backend(ct_frame* f) { return f->backend.c_str(); }
const char* ct_error() { return error.data(); }
void ct_quit(ct_frame* f) { f->quit=true; }

float tessel::detail::pixelDensity(ct_frame* f) {
    if (!f->mobileWindow) return 1;
    float scale=SDL_GetWindowPixelDensity(f->mobileWindow);
    return std::isfinite(scale) ? std::clamp(scale,1.f,3.f) : 1.f;
}

void ct_fill(ct_frame* f,ct_rect rect,uint32_t rgb) {
    ct_fill_rounded(f,rect,rgb,0);
}

void ct_fill_rounded(ct_frame* f,ct_rect rect,uint32_t rgb,float radius) {
    if (!visible(rect)) return;
    radius=std::isfinite(radius) && radius>0 ? std::min(radius,std::min(rect.w,rect.h)/2) : 0;
    f->protect([&] { f->renderer->fill(rect,rgb,radius); });
}

#ifdef TESSEL_TESTING
size_t uploadedGlyphs(ct_frame* f) { return f->renderer->uploaded; }
int partialPixels(ct_frame* f) { return f->renderer->partial; }
void probeInk(ct_frame* f, SDL_Rect area, int* ink) {
    f->renderer->probe(area,ink);
}
#endif

static void checkRaster(const SDL_Surface* source) {
    if (!source || source->format!=SDL_PIXELFORMAT_RGBA32 || source->w<=0 || source->h<=0 ||
        source->w>65535 || source->h>65535 || source->pitch<source->w*4)
        throw std::invalid_argument("expected a valid RGBA32 raster");
}
// Earlier statically linked Fast clients still import this entry from the
// shared window library. Their pixel storage is only valid during the call.
void tessel::detail::raster(ct_frame* f,ct_rect r,SDL_Surface* source,float opacity) {
    if (!visible(r) || !(opacity>0)) return;
    checkRaster(source);
    f->renderer->raster(r,source,std::min(opacity,1.f));
}
void tessel::detail::cachedRaster(ct_frame* f,ct_rect r,const std::shared_ptr<SDL_Surface>& source,float opacity) {
    if (!visible(r) || !(opacity>0)) return;
    checkRaster(source.get());
    f->renderer->cachedRaster(r,source,std::min(opacity,1.f));
}
void tessel::detail::translucent(ct_frame* f,ct_rect r,Uint32 c,float radius,float opacity) {
    if (visible(r) && opacity>0)
        f->renderer->translucent(r,c,std::clamp(radius,0.f,std::min(r.w,r.h)/2),std::min(1.f,opacity));
}
SDL_Surface* tessel::detail::typeset(const char* file,const char* fallback,int px,int style,const char* label,Uint32 color) {
    std::unique_ptr<TTF_Font,decltype(&TTF_CloseFont)> extra(nullptr,TTF_CloseFont);
    auto face=own<TTF_CloseFont>(TTF_OpenFont(file,float(px)));
    if (fallback && std::string_view(fallback)!=file) {
        extra=own<TTF_CloseFont>(TTF_OpenFont(fallback,float(px)));
        check(TTF_AddFallbackFont(face.get(),extra.get()));
    }
    TTF_SetFontStyle(face.get(),style);
    SDL_Color ink{Uint8(color>>16),Uint8(color>>8),Uint8(color),255};
    int w=0,h=0;
    // Shaping, fallback and a custom face can exceed the width estimated by
    // Fast. Keep the hard raster budget even for unusually wide viewports.
    const std::string_view original(label);
    std::string shortened;
    auto keep=original.size()/2;
    for (;;) {
        check(TTF_GetStringSize(face.get(),label,0,&w,&h));
        if (w<=16384 && h<=2048 && int64_t(w)*h<=4194304) break;
        if (!keep) throw std::invalid_argument("text raster exceeds budget");
        keep/=2;
        auto left=keep,right=original.size()-keep;
        while (left && continuationByte(original[left])) --left;
        while (right<original.size() && continuationByte(original[right])) ++right;
        shortened.assign(original.substr(0,left)).append("…").append(original.substr(right));
        label=shortened.c_str();
    }
    auto surface=own<SDL_DestroySurface>(TTF_RenderText_Blended(face.get(),label,0,ink));
    return SDL_ConvertSurface(surface.get(),SDL_PIXELFORMAT_RGBA32);
}

int tessel::detail::glyphAdvance(ct_frame* f,int px,char32_t before,char32_t current) {
    return f->font(px).measure(before,current).advance;
}

void ct_text(ct_frame* f,ct_rect r,const char* text,int px,uint32_t rgb,int align) {
    if (!text || !visible(r)) return;
    f->protect([&] {
        px=std::clamp(px,1,256);
        auto& font=f->font(px);
        float y=r.y;
        float bottom=std::min(r.y+r.h,float(f->height));
        if (y>=bottom || r.x>=f->width || r.x+r.w<=0) return;
        int step=font.lineSkip();
        tessel::layoutLines(text,int(r.w),[&](char32_t a,char32_t b){
            return font.measure(a,b);
        },tessel::Align(align),[&](tessel::Line&& line) {
            for (auto g:line.glyphs) {
                if (g.code==U' ' || r.x+g.x>=f->width) continue;
                auto [tex,offset]=font.image(*f->renderer,g.code);
                ct_rect dst{r.x+g.x,y+offset,float(tex->w),float(tex->h)};
                if (dst.x+dst.w>0 && dst.y+dst.h>0)
                    f->renderer->glyph(dst,r,rgb,tex);
            }
            y+=step;
            return y<bottom;
        });
    });
}

int ct_button(ct_frame* f,uint64_t id,ct_rect r,const char* label) {
    if (!visible(r)) return 0;
    bool hover=f->x>=r.x && f->x<r.x+r.w && f->y>=r.y && f->y<r.y+r.h;
    if (id && f->down && hover && !f->active) f->active=id;
    bool held=id && f->active==id;
    ct_fill_rounded(f,r,held && !f->up ? 0x164c48 : hover ? 0x117c70 : 0x11665f,9);
    ct_text(f,{r.x,r.y+std::max(0.f,(r.h-22)/2),r.w,std::min(24.f,r.h)},label,16,0xffffff,1);
    return held && hover && f->up;
}

int ct_run(const char* title,int w,int h,const char* font,ct_draw draw,void* data) {
    return tessel::detail::runWindow(title,w,h,font,draw,data,nullptr);
}

void tessel::detail::beginFrame(ct_frame* f,int w,int h) {
    f->width=w;
    f->height=h;
    f->renderer->begin(w,h);
}

void tessel::detail::presentFrame(ct_frame* f) {
    if (f->failed) throw std::runtime_error(ct_error());
    f->renderer->present();
}

int tessel::detail::runWindow(const char* title,int w,int h,const char* font,ct_draw draw,void* data,WindowLoop loop) {
    error[0]=0;
    try {
        if (!title || !font || (!draw && !loop) || w<1 || h<1) throw std::invalid_argument("Invalid window arguments");
        RunGuard guard;
        // Only the graph loop paints preedit text. Tell SDL before video
        // initialization so it sends TEXT_EDITING and keeps the native candidate UI.
        if (loop && !SDL_GetHint(SDL_HINT_IME_IMPLEMENTED_UI))
            check(SDL_SetHintWithPriority(SDL_HINT_IME_IMPLEMENTED_UI,"composition",SDL_HINT_DEFAULT));
        Session session;
        const char* driver=std::getenv("TESSEL_RENDERER");
#ifdef _WIN32
        if (!driver) driver="direct3d11";
        if (std::string_view(driver)!="direct3d11" && std::string_view(driver)!="vulkan")
#else
        if (!driver) driver="vulkan";
        if (std::string_view(driver)!="vulkan")
#endif
            throw std::invalid_argument("Unsupported TESSEL_RENDERER");
        auto flags=SDL_WINDOW_RESIZABLE | (std::string_view(driver)=="vulkan" ? SDL_WINDOW_VULKAN : 0);
        const bool mobile=loop && tessel::detail::mobileMode();
        if (mobile) flags|=SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_MAXIMIZED;
        auto win=own<SDL_DestroyWindow>(SDL_CreateWindow(title,w,h,flags));
        std::unique_ptr<tessel::Renderer> renderer;
#ifdef _WIN32
        if (std::string_view(driver)=="direct3d11")
            renderer=std::make_unique<D3DRenderer>(win.get());
        else
#endif
            renderer=tessel::makeVulkan(win.get());
        ct_frame f(renderer.get(),font,driver);
        if (mobile) f.mobileWindow=win.get();
        if (loop) {
            loop(win.get(),&f,data);
            return 0;
        }
        SDL_Event e{};
        do {
            f.down=f.up=false;
            switch (e.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED: return 0;
            case SDL_EVENT_MOUSE_MOTION: f.x=e.motion.x; f.y=e.motion.y; break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                if (e.button.button!=SDL_BUTTON_LEFT) continue;
                f.x=e.button.x; f.y=e.button.y;
                f.down=e.type==SDL_EVENT_MOUSE_BUTTON_DOWN;
                f.up=!f.down;
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST: f.active=0; [[fallthrough]];
            case SDL_EVENT_WINDOW_MOUSE_LEAVE: f.x=f.y=-1; break;
            case 0:
            case SDL_EVENT_WINDOW_EXPOSED:
            case SDL_EVENT_WINDOW_RESIZED:
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: break;
            default: continue;
            }
            check(SDL_GetWindowSize(win.get(),&f.width,&f.height));
            renderer->begin(f.width,f.height);
            draw(&f,data);
            if (f.failed) return -1;
            renderer->present();
            if (f.quit) return 0;
            if (f.up) f.active=0;
        } while (SDL_WaitEvent(&e));
        check(false);
    } catch (const std::exception& ex) {
        std::snprintf(error.data(),error.size(),"%s",ex.what());
    }
    return -1;
}
