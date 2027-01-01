#pragma once
#include <tessel/paint.hpp>
#include <memory>
#include <optional>
#include <string_view>

namespace tessel::detail {
struct SearchRoutes {
    static void watchSource(Column&, const std::string& key, ValueOut<ListModel>);
    static bool enteringList(const Column&);
};
struct Editor {
    explicit Editor(std::string initial);
    std::string value;
    int length, anchor, caret; // Unicode scalar offsets
    struct History;
    std::shared_ptr<const History> history;
    bool operator==(const Editor&) const = default;
};
int validateText(std::string_view);
// External strings without a known scalar count still need a forward decoder.
std::size_t byteAt(std::string_view, int scalarOffset);
// Borrowed validated UTF-8 and its exact scalar count. Offsets are in [0,count].
struct ValidatedText {
    std::string_view bytes;
    int count;
    struct Range { std::size_t start, length; };
    std::size_t byteAt(int offset) const;
    Range range(int first,int last) const;
};
bool validEdit(EditKind, bool hasText, int start, int length, bool extend);
Editor reduceEdit(Editor, const TextEdit&);

using Advance = std::function<int(int pixels, char32_t previous, char32_t current)>;
// Byte lengths of the retained ends, excluding the inserted ellipsis.
struct LineEnds { std::size_t prefix=0, suffix=0; };
std::string fitLine(std::string_view, float width, int pixels, const Advance&, LineEnds* = nullptr);
std::string fitCaption(std::string_view,const LineCaption&,float width,int pixels,const Advance&);
struct FieldLayout {
    ct_rect line;
    std::string visible;
    std::vector<float> stops;
    int first, caret, anchor, begin, end;
    std::size_t firstByte;
    bool hasSuffix;
    // Only a blurred preview can have a gap. Its endpoints and the
    // length refer to scalar offsets in the original text.
    struct Gap { int start, end, length; };
    std::optional<Gap> gap;
    float x(int offset) const;
    int hit(float x) const;
    void reveal(const RowSnapshot&, int position, const Advance&);
    bool canScroll(int direction) const;
    FieldLayout scroll(const RowSnapshot&, int direction, const Advance&) const;
};
FieldLayout layoutField(const RowSnapshot&, const Advance&);
// Only the window adapter knows the font. Record the resolved Place edits so
// replay and raw input clients never need the adapter's pixel measurements.
struct TextDrag {
    std::uint64_t id;
    FieldLayout layout;
    int last;
    std::optional<float> pressX;
    int direction=0;
    std::uint64_t due=0;
    static void route(Column&, Input, const Advance&, std::uint64_t now);
    static const FieldLayout* held(const Column&);
    // Monotonic milliseconds. A negative wait means no timer is needed.
    static int wait(const Column&, std::uint64_t now);
    static bool scroll(Column&, const Advance&, std::uint64_t now);
private:
    static constexpr std::uint64_t dwellMs=180, repeatMs=45;
    static bool extend(Column&, int pos);
};
struct FieldColors {
    std::uint32_t focus=0x117c70,border=0xb9cecb,paper=0xffffff,muted=0x637a77,selection=0xc6e9e3,caret=0x11665f;
    std::optional<std::uint32_t> ink{};
};
void paintField(Painter&, const RowSnapshot&, const FieldLayout&, FieldColors = {});
void paintMeasured(Painter&, const Snapshot&, const Advance&, const FieldLayout* focused=nullptr);
}
