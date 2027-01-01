#include "renderer.hpp"
#include <cstdio>

#include <initializer_list>
#include <stdexcept>

namespace {
void check(bool ok) {
    if (!ok) throw std::runtime_error(SDL_GetError());
}

void run() {
    std::unique_ptr<SDL_Window,decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Atlas LRU",128,96,SDL_WINDOW_VULKAN),SDL_DestroyWindow);
    check(bool(window));
    auto gpu=tessel::makeVulkan(window.get(),32,2);
    if (gpu->atlasPages!=1) throw std::runtime_error("Atlas should start with one page");
    auto mask=[&](Uint8 alpha,int width=32) {
        std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> surface(
            SDL_CreateSurface(width,32,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface);
        check(bool(surface));
        check(SDL_FillSurfaceRect(surface.get(),nullptr,SDL_MapSurfaceRGBA(surface.get(),255,255,255,alpha)));
        return gpu->upload(surface.get());
    };
    auto a=mask(255),b=mask(0),c=mask(255);
    using Glyph=std::shared_ptr<tessel::Texture>;
    auto frame=[&](Glyph left,Glyph right,size_t uploads,int expectedInk) {
        gpu->begin(128,96);
        ct_rect clip{0,0,128,96};
        gpu->glyph({0,0,32,32},clip,0,left);
        if (right) gpu->glyph({32,0,32,32},clip,0,right);
        int ink=-1;
        if (expectedInk>=0) gpu->probe({0,0,64,32},&ink);
        gpu->present();
        if (gpu->uploaded!=uploads || ink!=expectedInk)
            throw std::runtime_error("Unexpected atlas upload count or pixel coverage");
    };
    frame(a,b,2,1024); // Distinct alpha at identical coordinates on two layers.
    if (gpu->atlasPages!=2 || gpu->batches!=1) throw std::runtime_error("Atlas growth failed");
    frame(a,{},2,-1);
    frame(c,{},3,-1); // B is least recently used.
    frame(a,c,3,2048);
    frame(b,a,4,1024); // A is older but is referenced later in this draw.
    frame(a,b,4,1024);
    frame(c,{},5,1024);
    // Each page holds a narrow live tile and a stale tile. A full-width
    // glyph needs one page, so the two live tiles must move onto one page.
    auto narrow=mask(255,16),other=mask(0,16),stale=mask(0,16);
    auto draw=[&](std::initializer_list<Glyph> list) {
        gpu->begin(128,96);
        float x=0;
        for (auto& glyph:list) {
            gpu->glyph({x,0,float(glyph->w),32},{0,0,128,96},0,glyph);
            x+=glyph->w;
        }
    };
    draw({narrow,stale,other});
    gpu->present();
    draw({narrow,other,a});
    int compacted=0;
    gpu->probe({0,0,64,32},&compacted);
    gpu->present();
    if (compacted!=1536 || gpu->uploaded!=11)
        throw std::runtime_error("Atlas compaction failed");
    draw({a,b,c});
    int ink=0;
    gpu->probe({0,0,96,32},&ink);
    gpu->present();
    if (ink!=2048 || gpu->batches!=2)
        throw std::runtime_error("Atlas overflow lost glyphs");

    // Exercise the instance limit independently of the number of unique glyphs.
    gpu->begin(128,96);
    constexpr ct_rect clip{0,0,128,96};
    gpu->glyph({0,0,32,32},clip,0,a);
    for (int i=1;i<65536;++i) gpu->glyph({0,32,1,1},clip,0,b);
    gpu->fill({0,0,16,32},0xffffff);
    gpu->glyph({32,0,32,32},clip,0,c);
    gpu->probe({0,0,64,32},&ink);
    gpu->present();
    if (ink!=1536 || gpu->batches!=3)
        throw std::runtime_error("Instance splitting changed paint order");

    // Force different command offsets across two batches. The raster payload
    // must survive source destruction and retain alpha and command order.
    std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> patch(
        SDL_CreateSurface(2,2,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface);
    check(bool(patch));
    check(SDL_FillSurfaceRect(patch.get(),nullptr,SDL_MapSurfaceRGBA(patch.get(),0,20,240,255)));
    gpu->begin(128,96);
    gpu->raster({0,0,32,32},patch.get(),1);
    for (int i=1;i<32768;++i) gpu->fill({0,33,1,1},0xffffff);
    gpu->raster({32,0,32,32},patch.get(),1);
    patch.reset();
    gpu->translucent({0,0,16,32},0xffffff,0,0.95f);
    gpu->probe({0,0,64,32},&ink);
    gpu->present();
    if (gpu->batches!=2 || ink!=1536)
        throw std::runtime_error("RGBA batch offsets or alpha blending incorrect");

    // One opaque tile across both frame slots, with changing command counts.
    auto makePatch=[](Uint8 shade) {
        auto image=std::shared_ptr<SDL_Surface>(
            SDL_CreateSurface(128,96,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface);
        check(bool(image));
        check(SDL_FillSurfaceRect(image.get(),nullptr,SDL_MapSurfaceRGBA(image.get(),shade,shade,shade,255)));
        return image;
    };
    auto tile=makePatch(0);
    auto repeat=[&](bool shared) {
        auto base=gpu->rasterBytes;
        for (int i=0;i<12;++i) {
            gpu->begin(128,96);
            for (int n=0;n<i;++n) gpu->fill({0,33,1,1},0xffffff);
            if (shared) gpu->cachedRaster(clip,tile,1);
            else gpu->raster(clip,tile.get(),1);
            gpu->probe({0,0,64,32},&ink);
            gpu->present();
            if (ink!=2048) throw std::runtime_error("Missing RGBA pixels");
        }
        return gpu->rasterBytes-base;
    };
    auto direct=repeat(false), cached=repeat(true);
    if (direct!=12*128*96*4 || cached!=2*128*96*4 || gpu->rasterHits!=10)
        throw std::runtime_error("Frame slots should retain immutable rasters");
    std::printf("12 frames: %llu direct vs %llu cached RGBA bytes\n",
                (unsigned long long)direct,(unsigned long long)cached);

    // Exercise transient and shared offsets together across a batch boundary.
    auto white=makePatch(255);
    gpu->begin(128,96);
    gpu->cachedRaster({0,0,32,32},tile,1);
    for (int n=1;n<32768;++n) gpu->fill({0,33,1,1},0xffffff);
    gpu->cachedRaster({32,0,32,32},tile,1);
    gpu->raster({16,0,16,32},white.get(),1);
    gpu->probe({0,0,64,32},&ink);
    std::weak_ptr<SDL_Surface> old=tile;
    tile.reset();
    gpu->present();
    if (gpu->batches!=2 || ink!=1536) throw std::runtime_error("Mixed raster offsets incorrect");
    for (int i=0;i<2;++i) {
        gpu->begin(128,96);
        if (!old.expired()) throw std::runtime_error("Retained expired Fast image");
        gpu->cachedRaster(clip,white,1);
        gpu->probe({0,0,64,32},&ink);
        gpu->present();
        if (ink) throw std::runtime_error("Reused stale RGBA pixels");
    }

    // Keep the layer limit high and constrain only the actual memory budget.
    gpu.reset();
    constexpr uint64_t budget=1u<<20;
    gpu=tessel::makeVulkan(window.get(),1024,16,budget);
    auto full=[&](Uint8 alpha) {
        std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> surface(
            SDL_CreateSurface(1024,1024,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface);
        check(bool(surface));
        check(SDL_FillSurfaceRect(surface.get(),nullptr,SDL_MapSurfaceRGBA(surface.get(),255,255,255,alpha)));
        return gpu->upload(surface.get());
    };
    auto black=full(255),transparent=full(0);
    gpu->begin(128,96);
    gpu->glyph({0,0,1024,1024},clip,0,black);
    gpu->glyph({0,0,1024,1024},clip,0xffffff,transparent);
    gpu->fill({0,0,16,32},0xffffff);
    gpu->probe({0,0,64,32},&ink);
    gpu->present();
    if (gpu->atlasBytes>budget || gpu->atlasPages!=1 || gpu->batches!=2 || ink!=1536)
        throw std::runtime_error("Budget or blending regression");
    std::printf("%s: growth, LRU, memory budget and ordered batching passed\n",SDL_GetCurrentVideoDriver());
}
}
int main() {
    try {
        check(SDL_Init(SDL_INIT_VIDEO));
        run();
        SDL_Quit();
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr,"%s\n",e.what());
        SDL_Quit();
        return 1;
    }
}
