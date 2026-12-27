#pragma once
#include "tessel.hpp"
#include <functional>

namespace tessel {
struct Glyph { char32_t code; int x; };
struct Line { std::vector<Glyph> glyphs; int width=0; };
// Returns advance including pair kerning, and kerning applied before this glyph.
struct Metrics { int advance, kern=0; };
using Measure = std::function<Metrics(char32_t previous, char32_t current)>;
// Return false to stop after the current aligned line.
using LineSink = std::function<bool(Line&&)>;
void layoutLines(std::string_view utf8, int width, const Measure&, Align, const LineSink&);
std::vector<Line> layout(std::string_view utf8, int width, const Measure&, Align=Align::left);
}
