#pragma once
#include "fast.hpp"

namespace tessel::fast {
struct Options {
    std::string font, display, serif, mono;
    Assets assets;
    bool reducedMotion=false;
};
void run(Scene&, int width, int height, const Options&);
}
