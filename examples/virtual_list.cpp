#include <tessel/native.hpp>
#include <tessel/paint.hpp>
#include <algorithm>
#include <iostream>

int main(int argc,char** argv) try {
    if (argc!=2) { std::cerr << "virtual_list <font.ttf>\n"; return 2; }
    using namespace tessel;
    using Index = std::int64_t;
    constexpr Index count = 1'000'000;
    Graph g;
    Column ui(g,{16,6});
    ui.text("title","已选序号",{32,18});
    auto number = ui.number("chosen","已选序号",{32,20});
    auto list = ui.virtualList("items",count,[](Index i) {
        return "第 " + std::to_string(i+1) + " 项";
    },{36,16});
    auto offset = g.fold<Index>("offset",Index{0},[](Index first, Index lines) {
        return std::clamp<Index>(first+lines,0,count-1);
    });
    auto selected = g.fold<Index>("selection",Index{0},[](Index,Index i){ return i+1; });
    g.wire(list.scroll,offset.in);
    g.wire(offset.value,list.first);
    g.wire(list.activate,selected.in);
    g.wire(selected.value,number.value);
    ui.setLayout([](int width,int,std::span<ct_rect> boxes) {
        // The header and number share a line. The last box is the list viewport.
        float half = std::max(0.f,width/2.f-16);
        boxes[0].w = half;
        boxes[1] = {width/2.f,boxes[0].y,half,boxes[0].h};
        boxes[2].y = boxes[0].y+boxes[0].h+6;
    });
    ui.setPaint("chosen",[](Painter& p,const RowSnapshot& row) {
        p.rounded(row.bounds,0xd5eee9,6);
        p.text(row.bounds,row.text,row.pixels,0x11665f,true);
    });
    run("Tessel · 1,000,000",420,540,argv[1],ui);
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
