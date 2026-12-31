#pragma once
#include <tessel/column.hpp>

namespace tessel::detail {
// A platform projection of committed text. Never copy the IME candidate string
// into the accessibility tree or emit change events for uncommitted input.
struct TextChange {
    int start, oldEnd, newEnd;
    // Both versions have these same unchanged byte ranges. Extract one
    // null-terminated event payload at a time without seeking by scalar again.
    std::size_t prefix, suffix;
    std::string fragment(const std::string& value) const {
        return value.substr(prefix,value.size()-prefix-suffix);
    }
};
struct AccessibleText {
    std::string value;
    int count, anchor, caret;
    explicit AccessibleText(const RowSnapshot&);
    std::string slice(int start, int end) const;
    int character(int offset) const;
    std::pair<int,int> rangeAt(int offset, unsigned granularity) const;
    std::pair<int,int> selection() const;
    TextChange changeFrom(const AccessibleText& before) const;
};

// Resolve the current generation on the UI thread. These operations reuse the
// same focus and edit events (including recording) as physical input.
bool setAccessibleText(Column&, std::uint64_t id, std::string value);
bool selectAccessibleText(Column&, std::uint64_t id, int anchor, int caret);
bool replaceAccessibleRange(Column&, std::uint64_t id, int start, int end, std::string value);
}
