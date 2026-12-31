#pragma once
#include "column.hpp"
#include <vector>

namespace tessel {
// A structured heading for a single-line label. Only the drawing may
// abbreviate it. The text slot and accessible name keep the complete text.
struct LineCaption {
    std::string title, compact;
    // When supplied, try compact and then these alternatives in order.
    // Keep each heading whole (e.g. a count or a negative status). If none
    // fits, show only an ellipsis, or nothing below the ellipsis width.
    std::vector<std::string> alternatives{};
};
// Both native and offscreen rendering consume the same immutable display list.
struct Painter {
    virtual ~Painter() = default;
    virtual void rounded(ct_rect, std::uint32_t color, float radius) = 0;
    virtual void text(ct_rect, const std::string&, int pixels, std::uint32_t color, bool centered) = 0;
    // Keep both ends of a long label with a middle ellipsis. The default
    // uses estimated glyph advances and forwards the result to text().
    virtual void singleLine(ct_rect, const std::string&, int pixels, std::uint32_t color, bool centered=false);
    // When title prefixes the label, keep it intact before fitting the tail.
    // If the title alone is too wide, show compact instead.
    virtual void captionLine(ct_rect, const std::string&, const LineCaption&, int pixels, std::uint32_t color);
};
void paint(Painter&, const Snapshot&);
std::string svg(const Snapshot&);
}
