#include <tessel/fast_native.hpp>
#include "animated.hpp"
#include "window.hpp"
#include <algorithm>
#include <cmath>
#include <tuple>

namespace tessel::fast {
namespace {
using Surface=std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)>;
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
struct Player final : detail::Animator {
    Scene& scene;
    const Options& options;
    std::map<std::tuple<Face,int,Uint32,std::string>,Surface> text;
    std::map<std::string,Surface> sources;
    std::map<std::tuple<std::string,int,int,int,int>,Surface> images;
    std::size_t bytes=0;
    Player(Scene& scene,const Options& opts) : scene(scene), options(opts) {}
    void charge(std::size_t n) {
        if (n>64*1024*1024) throw std::length_error("oversized Fast image");
        if (bytes+n>96*1024*1024) { text.clear(); images.clear(); bytes=0; }
        bytes+=n;
    }
    SDL_Surface* crop(const Sprite& sprite) {
        auto file=options.assets.find(sprite.atlas);
        if (file==options.assets.end()) return nullptr;
        auto [x,y,w,h]=sprite.source;
        auto key=std::make_tuple(sprite.atlas,int(x),int(y),int(w),int(h));
        if (auto it=images.find(key);it!=images.end()) return it->second.get();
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
        return images.emplace(key,std::move(part)).first->second.get();
    }
    SDL_Surface* label(const Command& c) {
        auto key=std::make_tuple(c.face,c.pixels,c.color,c.text);
        if (auto it=text.find(key);it!=text.end()) return it->second.get();
        auto font=options.font;
        if (c.face==Face::Display && !options.display.empty()) font=options.display;
        if (c.face==Face::Serif && !options.serif.empty()) font=options.serif;
        if (c.face==Face::Mono && !options.mono.empty()) font=options.mono;
        int style=c.face==Face::Bold || (c.face==Face::Display && options.display.empty()) ? 1 :
                  c.face==Face::Serif && options.serif.empty() ? 2 : 0;
        auto result=own(detail::typeset(font.c_str(),options.font.c_str(),c.pixels,style,c.text.c_str(),c.color));
        charge(std::size_t(result->pitch)*result->h);
        return text.emplace(std::move(key),std::move(result)).first->second.get();
    }
    bool draw(Frame f,const Snapshot&,std::uint64_t elapsed) override {
        auto pic=scene.sample(elapsed,options.reducedMotion);
        for (const auto& cmd:pic.commands) {
            if (cmd.opacity<=0) continue;
            auto dst=cmd.bounds;
            SDL_Surface* surface=nullptr;
            if (cmd.kind==Command::Kind::Image) surface=crop(cmd.sprite);
            if (cmd.kind==Command::Kind::Text) {
                surface=label(cmd);
                bool fit=cmd.face==Face::Display || cmd.face==Face::Serif;
                float ratio=std::min(1.f,dst.h/surface->h);
                float width=fit ? dst.w : std::min(dst.w,surface->w*ratio);
                float height=surface->h*ratio;
                if (cmd.center) dst.x+=(dst.w-width)/2;
                dst.y+=(dst.h-height)/2;
                dst.w=width; dst.h=height;
                dst.x=std::round(dst.x); dst.y=std::round(dst.y);
            }
            if (surface) detail::raster(f.raw,dst,surface,cmd.opacity);
            else if (cmd.opacity<1) detail::translucent(f.raw,dst,cmd.color,cmd.radius,cmd.opacity);
            else f.fill_rounded(dst,cmd.color,cmd.radius);
        }
        return pic.animating;
    }
};
}
void run(Scene& scene,int width,int height,const Options& options) {
    Player player{scene,options};
    detail::runAnimated(scene.name().c_str(),width,height,options.font.c_str(),scene.column(),player);
}
}
