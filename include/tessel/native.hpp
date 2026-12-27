#pragma once
#include "column.hpp"
#include "tessel.hpp"

namespace tessel {
// Paint consumes only immutable display data. It never reads or updates the graph.
void paint(Frame, const Snapshot&);
void run(const char* title, int width, int height, const char* font, Column& column);
}
