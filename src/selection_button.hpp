#pragma once
#include <tessel/column.hpp>

namespace tessel::detail {
// Route the key shown at the time of the click, even if the graph has
// already advanced beyond the snapshot used for hit testing.
struct SelectionButton {
    ValueIn<std::int64_t> key;
    EventOut<std::int64_t> request;
    static SelectionButton add(Column&,const std::string&,std::string,RowStyle);
};
}
