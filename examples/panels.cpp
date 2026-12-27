#include "counter_panel.hpp"
#include <tessel/native.hpp>
#include <iostream>

int main(int argc, char** argv) try {
    if (argc != 2) { std::cerr << "panels <font.ttf>\n"; return 2; }
    tessel::Graph g;
    tessel::Column ui(g,{24,10});
    auto left = ui.mount("left", CounterPanel{"计数器 A"});
    auto right = ui.mount("right", CounterPanel{"计数器 B",10});
    auto reset = ui.button("reset","全部重置");
    g.wire(reset.activate,left.ports.reset);
    g.wire(reset.activate,right.ports.reset);
    tessel::run("Tessel Panels",420,440,argv[1],ui);
} catch (const std::exception& ex) {
    std::cerr << ex.what() << '\n';
    return 1;
}
