#include <tessel/graph.hpp>
#include <iostream>

int main() {
    tessel::Graph g;
    auto plus = g.events("plus");
    auto count = g.counter("count");
    auto label = g.map<std::int64_t, std::string>("total",
        [](auto n) { return std::to_string(n); });

    g.wire(plus, count.inc);
    g.wire(count.value, label.in);
    g.validate();
    std::cout << g.read(label.out) << '\n';
    g.emit(plus);
    g.emit(plus);
    g.tick();
    std::cout << g.read(label.out) << '\n';
}
