#pragma once
#include <tessel/column.hpp>
#include <memory>
#include <optional>

namespace tessel::detail {
// The press owns one published result set. Keep neither its rows nor an
// index into the view, since scrolling itself replaces the visible slice.
struct ListGesture {
    std::uint64_t owner;
    float pitch;
    std::weak_ptr<const void> model;

    static std::optional<ListGesture> pressed(const Column&);
    bool matches(const Column&,float x,float y) const;
};
}
