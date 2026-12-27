#pragma once
#include <tessel/paint.hpp>

namespace tessel::detail {
// Freeze backend-independent commands. Snapshots never own application code.
std::shared_ptr<const Drawing> draw(const RowSnapshot&, const RowPaint&);
}
