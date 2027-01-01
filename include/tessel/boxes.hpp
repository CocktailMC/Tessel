#pragma once
#include "column.hpp"

namespace tessel {
namespace detail { struct BoxPass; }

// Geometry only. Items name existing rows or whole virtual lists. A group
// creates no node, scope, focus target or additional snapshot entry.
class Box {
    friend struct detail::BoxPass;
    enum class Kind { Item, Row, Column, Grid };
    Kind kind;
    std::string key;
    std::vector<Box> children;
    std::size_t columns=1;
    std::optional<float> spacing;
    struct Track { float weight, minimum, maximum; };
    std::optional<Track> track;
    explicit Box(Kind k) : kind(k) {}
    static Box group(Kind,std::vector<Box>);
public:
    static Box item(std::string key);
    static Box row(std::vector<Box>);
    static Box column(std::vector<Box>);
    static Box grid(std::size_t columns,std::vector<Box>);

    // Apply to the preceding expression. Size is on the parent's main axis.
    Box fixed(float pixels) &&;
    Box flex(float weight=1, float minimum=0,
             float maximum=std::numeric_limits<float>::infinity()) &&;
    Box gap(float pixels) &&;
};
}
