#pragma once
#include <SDL3/SDL.h>
#include <tessel/tessel.h>

namespace tessel::detail {
// Shared platform setup. Legacy ct_draw clients retain their original event loop.
using WindowLoop = void (*)(SDL_Window*, ct_frame*, void*);
int runWindow(const char*, int, int, const char*, ct_draw, void*, WindowLoop);
void beginFrame(ct_frame*, int, int);
void presentFrame(ct_frame*);
int glyphAdvance(ct_frame*,int pixels,char32_t before,char32_t current);
}
