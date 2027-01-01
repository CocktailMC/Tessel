#pragma once
#include "fast_internal.hpp"

namespace tessel::fast::internal {
struct Selection;
struct ListBinding {
    EventOut<Index> activated;
    ValueOut<Selection> current;
    EventOut<Index> guard(Graph&,const std::string& button,EventOut<Index> request) const;
    EventOut<std::string> notice(Graph&,const std::string& name,EventOut<Index> accepted,
                                 const std::string& prefix) const;
};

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
    ListBinding bind(Column&,const Widget&,KeyedListPorts,States&,Captions&) const;
};
}
