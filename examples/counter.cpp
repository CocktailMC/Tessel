#include <tessel/native.hpp>
#include <cstdio>

int main(int argc,char** argv) {
    if (argc<2) { std::puts("counter <font.ttf>"); return 2; }
    try {
        tessel::Graph g;
        auto count = g.counter("count");
        tessel::Column ui(g,{.padding=32, .gap=8});
        ui.text("brand","COCKTAIL   /   TESSEL",{30,16,0x11665f});
        ui.text("heading","点击计数器",{54,32});
        auto label = ui.number("total","计数",{78,52});
        auto plus = ui.button("plus","点击  +1",{50,16});
        ui.backend("renderer",{30,14,0x486964,12});

        g.wire(plus.activate,count.inc);
        g.wire(count.value,label.value);
        tessel::run("Cocktail Tessel",480,340,argv[1],ui);
    } catch (const std::exception& e) { std::puts(e.what()); return 1; }
}
