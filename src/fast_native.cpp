#include <tessel/fast_native.hpp>
#include "animated.hpp"
#include "window.hpp"
#ifdef TESSEL_TESTING
#include "native_test.hpp"
#endif
#include <algorithm>
#include <cmath>
#include <tuple>

namespace tessel::fast {
namespace {
using Surface=std::shared_ptr<SDL_Surface>;
Surface own(SDL_Surface* surface) {
    if (!surface) throw std::runtime_error(SDL_GetError());
    return {surface,SDL_DestroySurface};
}
Surface load(const std::string& path) {
#if SDL_VERSION_ATLEAST(3,4,0)
    if (path.ends_with(".png") || path.ends_with(".PNG")) return own(SDL_LoadPNG(path.c_str()));
#endif
    return own(SDL_LoadBMP(path.c_str()));
}
// Run once on the detached RGBA32 crop, before it enters the immutable
// cache. Do not key enclosed areas of the same color (e.g. snow or text).
void keyEdges(SDL_Surface* image,Uint32 key,int tolerance) {
    const int w=image->w,h=image->h;
    std::vector<int> stack;
    auto visit=[&](int x,int y) {
        auto* p=static_cast<Uint8*>(image->pixels)+size_t(y)*image->pitch+x*4;
        if (!p[3]) return;
        for (int i=0;i<3;++i)
            if (std::abs(int(p[i])-int((key>>(16-8*i))&255))>tolerance) return;
        p[3]=0;
        stack.push_back(y*w+x);
    };
    for (int x=0;x<w;++x) { visit(x,0); visit(x,h-1); }
    for (int y=0;y<h;++y) { visit(0,y); visit(w-1,y); }
    while (!stack.empty()) {
        int x=stack.back()%w,y=stack.back()/w;
        stack.pop_back();
        if (x) visit(x-1,y);
        if (x+1<w) visit(x+1,y);
        if (y) visit(x,y-1);
        if (y+1<h) visit(x,y+1);
    }
}
struct Player final : detail::Animator,detail::FrameTimer {
    Scene& scene;
    const Options& options;
    std::map<std::tuple<Face,int,Uint32,std::string>,Surface> text;
    std::map<std::string,Surface> sources;
    std::map<std::tuple<std::string,int,int,int,int,std::optional<Uint32>,int>,Surface> images;
    std::size_t bytes=0;
    Player(Scene& scene,const Options& opts) : scene(scene), options(opts) {}
    void charge(std::size_t n) {
        if (n>64*1024*1024) throw std::length_error("oversized Fast image");
        if (bytes+n>96*1024*1024) { text.clear(); images.clear(); bytes=0; }
        bytes+=n;
    }
    Surface crop(const Sprite& sprite) {
        auto file=options.assets.find(sprite.atlas);
        if (file==options.assets.end()) return nullptr;
        auto [x,y,w,h]=sprite.source;
        auto key=std::make_tuple(sprite.atlas,int(x),int(y),int(w),int(h),sprite.key,sprite.tolerance);
        if (auto it=images.find(key);it!=images.end()) return it->second;
        if (!sources.contains(sprite.atlas)) {
            auto src=load(file->second);
            if (std::int64_t(src->w)*src->h>16*1024*1024 || sources.size()>=16)
                throw std::length_error("oversized Fast atlas");
            if (!SDL_SetSurfaceBlendMode(src.get(),SDL_BLENDMODE_NONE)) throw std::runtime_error(SDL_GetError());
            sources.emplace(sprite.atlas,std::move(src));
        }
        auto src=sources.at(sprite.atlas).get();
        if (x+w>src->w || y+h>src->h) throw std::invalid_argument("sprite outside atlas: "+sprite.atlas);
        charge(std::size_t(w)*int(h)*4);
        auto part=own(SDL_CreateSurface(int(w),int(h),SDL_PIXELFORMAT_RGBA32));
        SDL_Rect area{int(x),int(y),int(w),int(h)};
        if (!SDL_BlitSurface(src,&area,part.get(),nullptr)) throw std::runtime_error(SDL_GetError());
        if (sprite.key) keyEdges(part.get(),*sprite.key,sprite.tolerance);
        return images.emplace(key,std::move(part)).first->second;
    }
    Surface label(const Command& c,int pixels) {
        auto key=std::make_tuple(c.face,pixels,c.color,c.text);
        if (auto it=text.find(key);it!=text.end()) return it->second;
        auto font=options.font;
        if (c.face==Face::Display && !options.display.empty()) font=options.display;
        if (c.face==Face::Serif && !options.serif.empty()) font=options.serif;
        if (c.face==Face::Mono && !options.mono.empty()) font=options.mono;
        int style=c.face==Face::Bold || (c.face==Face::Display && options.display.empty()) ? 1 :
                  c.face==Face::Serif && options.serif.empty() ? 2 : 0;
        auto result=own(detail::typeset(font.c_str(),options.font.c_str(),pixels,style,c.text.c_str(),c.color));
        charge(std::size_t(result->pitch)*result->h);
        return text.emplace(std::move(key),std::move(result)).first->second;
    }
    int schedule(std::uint64_t elapsed) override {
        auto notice=scene.advanceTime(elapsed);
        auto frame=scene.nextFrameDelay();
        // Active animations already request the next display frame. Only
        // delayed motion needs to compete with the notification deadline.
        if (frame>0 && (notice<0 || frame<notice)) return frame;
        return notice;
    }
    bool draw(Frame f,const Snapshot&,std::uint64_t elapsed) override {
        const float density=detail::pixelDensity(f.raw);
        auto pic=scene.sampleMeasured(elapsed,options.reducedMotion,[&](int size,char32_t prev,char32_t cp) {
            return detail::glyphAdvance(f.raw,size,prev,cp);
        });
        for (const auto& cmd:pic.commands) {
            if (cmd.opacity<=0) continue;
            auto dst=cmd.bounds;
            Surface surface;
            if (cmd.kind==Command::Kind::Image) surface=crop(cmd.sprite);
            if (cmd.kind==Command::Kind::Text) {
                if (cmd.face==Face::Field) {
                    f.text(dst,cmd.text,cmd.pixels,cmd.color);
                    continue;
                }
                // Rasterize at the backing surface density. Keep geometry,
                // hit testing and the editor's caret in logical units.
                int pixels=std::clamp(int(std::round(cmd.pixels*density)),1,512);
                surface=label(cmd,pixels);
                bool fit=cmd.face==Face::Display || cmd.face==Face::Serif;
                float ratio=std::min(float(cmd.pixels)/pixels,dst.h/surface->h);
                float width=fit ? dst.w : std::min(dst.w,surface->w*ratio);
                float height=surface->h*ratio;
                if (cmd.center) dst.x+=(dst.w-width)/2;
                dst.y+=(dst.h-height)/2;
                dst.w=width; dst.h=height;
                dst.x=std::round(dst.x*density)/density;
                dst.y=std::round(dst.y*density)/density;
            }
            if (surface) detail::cachedRaster(f.raw,dst,surface,cmd.opacity);
            else if (cmd.opacity<1) detail::translucent(f.raw,dst,cmd.color,cmd.radius,cmd.opacity);
            else f.fill_rounded(dst,cmd.color,cmd.radius);
        }
        return scene.nextFrameDelay()==0;
    }
};
}
void run(Scene& scene,int width,int height,const Options& options) {
    Player player{scene,options};
    detail::runAnimated(scene.name().c_str(),width,height,options.font.c_str(),scene.column(),player);
}
#ifdef TESSEL_TESTING
void runProbed(Scene& scene,int width,int height,const Options& options,detail::FrameProbe probe,void* data) {
    Player player{scene,options};
    detail::runProbed(scene.name().c_str(),width,height,options.font.c_str(),scene.column(),probe,data,&player);
}
#endif
}
