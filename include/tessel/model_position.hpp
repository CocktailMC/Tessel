#pragma once
#include <tessel/column.hpp>
#include <algorithm>

namespace tessel {
// A result set owns its scroll position. Only the count and current index
// belong in the reducer state, so old models need not survive a replacement.
struct ModelPosition {
    using Index = std::int64_t;
    struct Ports {
        ValueIn<ListModel> items;
        EventIn<Index> scroll;
        ValueOut<Index> first, count;
    };
    Ports operator()(Graph& g) const {
        struct Position {
            Index first, count;
            bool operator==(const Position&) const = default;
        };
        auto state=g.resetFold<ListModel,Index,Position>("position",
            [](const ListModel& rows){return Position{0,Index(rows.size())};},
            [](Position p,Index delta){
                auto last=std::max<Index>(0,p.count-1);
                p.first+=std::clamp(delta,-p.first,last-p.first);
                return p;
            });
        auto first=g.map<Position,Index>("first",[](Position p){return p.first;});
        auto count=g.map<Position,Index>("count",[](Position p){return p.count;});
        g.wire(state.value,first.in);
        g.wire(state.value,count.in);
        return {g.expose(state.reset),g.expose(state.in),g.expose(first.out),g.expose(count.out)};
    }
};
}
