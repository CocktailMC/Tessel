#pragma once
#include <tessel/column.hpp>

namespace tessel::detail {
// Copy a displayed value into the input batch immediately before a control
// fires. The graph may already have moved on since the last presentation.
struct ActionKey {
    ValueOut<std::int64_t> value, input;
    std::int64_t published=0, next=0;
    void bind(Column&,const std::string& control) const;
};
}
