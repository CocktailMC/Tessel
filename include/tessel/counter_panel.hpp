#pragma once
#include <tessel/column.hpp>
#include <limits>

namespace tessel {
struct CounterPanel {
    std::string title;
    std::int64_t initial = 0;

    struct Ports {
        tessel::EventIn<tessel::Unit> reset;
        tessel::ValueOut<std::int64_t> value;
    };
    Ports operator()(tessel::Graph& g, tessel::Column& ui) const {
        ui.text("title",title,{30,18,0x11665f});
        auto label = ui.number("total",title,{56,36});
        auto plus = ui.button("plus",title+"  +1");
        enum class Command { Add, Reset };
        auto add = g.filterMap<Unit,Command>("add",[](Unit){ return Command::Add; });
        auto reset = g.filterMap<Unit,Command>("reset",[](Unit){ return Command::Reset; });
        auto commands = g.merge<Command>("commands");
        auto count = g.fold<Command>("count",initial,[start=initial](std::int64_t n, Command cmd){
            if (cmd == Command::Reset) return start;
            if (n == std::numeric_limits<std::int64_t>::max()) throw std::overflow_error("counter overflow");
            return n+1;
        });
        g.wire(plus.activate,add.in);
        g.wire(add.out,commands.left);
        g.wire(reset.out,commands.right);
        g.wire(commands.out,count.in);
        g.wire(count.value,label.value);
        return {g.expose(reset.in),g.expose(count.value)};
    }
};
}
