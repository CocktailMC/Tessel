#pragma once
#include <string_view>

namespace tessel::detail {
// Crochemore–Perrin Two-Way search. The pattern is borrowed for one
// filter pass. Only its factorization is shared between labels.
class TwoWaySearch {
    struct Factor {
        std::size_t cut, period;
    };
    std::string_view pattern;
    Factor factor;
    std::size_t overlap=0;

    static Factor maximalSuffix(std::string_view,bool reverse);
public:
    explicit TwoWaySearch(std::string_view query);
    bool contains(std::string_view text) const;
};
}
