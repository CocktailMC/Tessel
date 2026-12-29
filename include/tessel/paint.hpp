#pragma once
#include "column.hpp"

namespace tessel {
// Both native and offscreen rendering consume the same immutable display list.
struct Painter {
    virtual ~Painter() = default;
    virtual void rounded(ct_rect, std::uint32_t color, float radius) = 0;
    virtual void text(ct_rect, const std::string&, int pixels, std::uint32_t color, bool centered) = 0;
    // Keep both ends of a long label with a middle ellipsis. The default
    // uses estimated glyph advances and forwards the result to text().
    virtual void singleLine(ct_rect, const std::string&, int pixels, std::uint32_t color, bool centered=false);
};
void paint(Painter&, const Snapshot&);
std::string svg(const Snapshot&);
}
