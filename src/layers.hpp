#pragma once
#include <tessel/column.hpp>

namespace tessel::detail {
// A graph projection. Zero identifies the page, positive IDs identify
// layers. Keep opener keys so invocation and pointer input restore identically.
struct LayerEntry {
    std::size_t id;
    std::string opener;
    bool operator==(const LayerEntry&) const = default;
};
struct LayerStack {
    std::vector<LayerEntry> entries;
    std::size_t page=0;
    std::size_t active() const { return entries.empty()?0:entries.back().id; }
    bool operator==(const LayerStack&) const = default;
};
enum class Semantic { Default, Menu, MenuItem, Dialog, Notification };
struct LayerRoutes {
    static void tag(Column&,const std::string&,Semantic);
    static Semantic semantic(const Column&,const RowSnapshot&);
    static constexpr std::int64_t dismiss=-1, back=-2, forward=-3, go=-4;
    struct Layer { std::string panel; bool menu; };
    ValueOut<LayerStack> stack;
    EventOut<std::int64_t> request;
    std::vector<Layer> layers;
    std::vector<std::string> pages;
    void bind(Column&, const std::vector<std::size_t>& membership,
              const std::vector<std::string>& triggers) &&;
};
}
