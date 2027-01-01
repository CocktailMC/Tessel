#pragma once
#include <SDL3/SDL.h>
#include <tessel/tessel.h>
#include <memory>
#include <stdexcept>

namespace tessel {
struct Texture {
    int w, h;
    virtual ~Texture() = default;
};
struct Renderer {
#ifdef TESSEL_TESTING
    size_t uploaded=0, batches=0;
    uint32_t atlasPages=0;
    uint64_t atlasBytes=0;
    int partial=0;
    uint64_t rasterBytes=0, rasterHits=0;
#endif
    virtual ~Renderer() = default;
    virtual std::shared_ptr<Texture> upload(SDL_Surface*) = 0;
    virtual void begin(int w, int h) = 0;
    virtual void fill(ct_rect, uint32_t, float radius=0) = 0;
    virtual void glyph(ct_rect dst, ct_rect clip, uint32_t, std::shared_ptr<Texture>) = 0;
    // RGBA32, straight alpha. Consume or copy the surface during this call.
    virtual void raster(ct_rect, SDL_Surface*, float) { throw std::logic_error("raster unsupported"); }
    virtual void translucent(ct_rect r,uint32_t c,float radius,float) { fill(r,c,radius); }
    virtual void present() = 0;
    // Optional pixel probe for integration tests. Coordinates are physical pixels.
    virtual void probe(SDL_Rect, int*) = 0;
    // Fast owns these immutable, shared RGBA images. Ordinary raster() callers
    // may still overwrite or destroy their pixels immediately after submission.
    virtual void cachedRaster(ct_rect r,const std::shared_ptr<SDL_Surface>& image,float opacity) {
        raster(r,image.get(),opacity);
    }
};
std::unique_ptr<Renderer> makeVulkan(SDL_Window*);
std::unique_ptr<Renderer> makeVulkan(SDL_Window*,int side,uint32_t maxLayers,uint64_t budgetBytes=16ull<<20);
}
#ifdef TESSEL_TESTING
size_t uploadedGlyphs(ct_frame*);
int partialPixels(ct_frame*);
void probeInk(ct_frame*, SDL_Rect, int*);
#endif
