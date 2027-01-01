#pragma once
#include <tessel/boxes.hpp>
#include <map>

namespace tessel::detail {
struct BoxPass {
    using Keys=std::map<std::string,std::size_t>;
    // A named plan can outlive a mounted instance. Ignore removed rows,
    // but never silently discard new rows that have no place in the plan.
    static void validate(const Box&,const Keys&,bool allowRemoved);
    static void arrange(const Box&,const Keys&,ColumnStyle,int width,int height,
                        std::span<const float> before,std::span<ct_rect>);
    struct Cell {
        const Box& box;
        double height=0;
        std::size_t index=0;
        std::vector<Cell> children{};
        std::vector<double> lines{};
    };
    const Keys& keys;
    double gap;
    std::span<const float> before;
    std::span<ct_rect> bounds;
    bool measure(Cell&) const;
    struct Edges { double left, top, right, bottom; };
    void place(const Cell&,Edges) const;
    static std::vector<double> lengths(const Cell&,double available);
};
}
