#pragma once
#include <SDL3/SDL.h>
#include <cstdlib>
#include <memory>
#include <tessel/tessel.h>

namespace tessel::detail {
inline bool mobileMode() {
    const auto value=std::getenv("TESSEL_MOBILE");
    return value && value[0]=='1' && !value[1];
}
float pixelDensity(ct_frame*);
// Shared platform setup. Legacy ct_draw clients retain their original event loop.
using WindowLoop = void (*)(SDL_Window*, ct_frame*, void*);
int runWindow(const char*, int, int, const char*, ct_draw, void*, WindowLoop);
void beginFrame(ct_frame*, int, int);
void presentFrame(ct_frame*);
void raster(ct_frame*,ct_rect,SDL_Surface*,float opacity);
void cachedRaster(ct_frame*,ct_rect,const std::shared_ptr<SDL_Surface>&,float opacity);
void translucent(ct_frame*,ct_rect,Uint32,float radius,float opacity);
SDL_Surface* typeset(const char* font, const char* fallback, int pixels, int style, const char* label, Uint32 color);
int glyphAdvance(ct_frame*,int pixels,char32_t before,char32_t current);
}
