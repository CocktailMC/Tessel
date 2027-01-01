#pragma once
#include "fast_internal.hpp"

namespace tessel::fast::internal {
struct DataSource {
    EventOut<ListModel> replace;
    EventOut<Unit> failure;
    EventOut<Index> command;
    ValueOut<ListModel> rows;
    Loader loader{};
    std::optional<std::stop_source> worker{};

    static DataSource build(Graph&,const std::string&,States&,Captions&);
    void set(Graph&,ListModel);
    void reload(Graph&);
    void cancel(Graph&);
    EventOut<Index> bind(Column&,const Widget&,KeyedListPorts,States&,Captions&) const;
};
}
