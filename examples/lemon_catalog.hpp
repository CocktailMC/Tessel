#pragma once
#include <tessel/column.hpp>
#include <algorithm>
#include <array>
#include <set>

namespace tessel::lemon {
constexpr std::array fields{"saves","mods","resourcepacks","shaderpacks"};
struct Catalog {
    struct Instance {
        std::string name, label;
        std::array<ListModel,4> contents{};
    };
    std::vector<Instance> instances;
    ListModel names;
    explicit Catalog(const ListModel& lines,std::stop_token stop={}) {
        if (!lines.size() || lines.at(0).label!="lemon-instances-v1")
            throw std::invalid_argument("expected a lemon-instances-v1 catalog");
        std::vector<ListItem> namesList;
        std::set<std::string> seen;
        std::array<std::vector<ListItem>,4> groups;
        auto flush=[&] {
            if (instances.empty()) return;
            auto& entry=instances.back();
            for (std::size_t i=0;i<groups.size();++i) {
                entry.contents[i]=ListModel(std::move(groups[i]));
                groups[i].clear();
            }
        };
        for (std::size_t i=1;i<lines.size();++i) {
            if (stop.stop_requested()) throw std::runtime_error("catalog read cancelled");
            auto& line=lines.at(i);
            auto split=line.label.find(' ');
            auto error=[&]{return std::invalid_argument("invalid catalog line "+std::to_string(i+1));};
            if (split==std::string::npos || split+1==line.label.size()) throw error();
            auto key=line.label.substr(0,split);
            auto value=line.label.substr(split+1);
            if (key=="instance") {
                if (!seen.insert(value).second) throw error();
                flush();
                instances.push_back({value,{}});
                namesList.push_back({std::uint32_t(instances.size()),std::move(value)});
            } else if (instances.empty()) throw error();
            else if (key=="label" && instances.back().label.empty())
                instances.back().label=std::move(value);
            else {
                auto field=std::ranges::find(fields,key);
                if (field==fields.end()) throw error();
                // Different categories may contain the same text. Never recycle
                // a focused row ID across a category or instance switch.
                groups[field-fields.begin()].push_back({line.key,std::move(value)});
            }
        }
        flush();
        names=ListModel(std::move(namesList));
    }
};
}
