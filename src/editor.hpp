#pragma once
#include <tessel/paint.hpp>
#include <string_view>

namespace tessel::detail {
struct Editor {
    std::string value;
    int anchor, caret;
    bool operator==(const Editor&) const = default;
};
int validateText(std::string_view);
std::size_t byteAt(std::string_view, int scalarOffset);
Editor reduceEdit(Editor, const TextEdit&);

using Advance = std::function<int(int pixels, char32_t previous, char32_t current)>;
std::string fitLine(std::string_view, float width, int pixels, const Advance&);
struct FieldLayout {
    ct_rect line;
    std::string visible;
    std::vector<float> stops;
    int first, caret, anchor, begin, end;
    float x(int offset) const;
    int hit(float x) const;
};
FieldLayout layoutField(const RowSnapshot&, const Advance&);
// Only the window adapter knows the font. Record the resolved Place edits so
// replay and raw input clients never need the adapter's pixel measurements.
struct TextDrag {
    std::uint64_t id;
    FieldLayout layout;
    int last;
    static void route(Column&, Input, const Advance&);
    static const FieldLayout* held(const Column&);
};
void paintField(Painter&, const RowSnapshot&, const FieldLayout&);
void paintMeasured(Painter&, const Snapshot&, const Advance&, const FieldLayout* focused=nullptr);
}
