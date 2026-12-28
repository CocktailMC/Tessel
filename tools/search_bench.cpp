// End-to-end headless Flow search. Times are observations, never pass/fail thresholds.
#include <tessel/flow.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>

namespace {
using namespace tessel::flow;
using Clock=std::chrono::steady_clock;
auto elapsed(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-start).count();
}

void bench(int count) {
    Graph g;
    auto model=[&] {
        std::string lines;
        for (int i=1;i<=count;++i) lines+="行号 #"+std::to_string(i)+"\r\n";
        auto start=Clock::now();
        auto data=g.modelLines("data",lines);
        std::cout<<count<<" rows, parse and create source "<<elapsed(start)<<" us\n";
        return data;
    }();
    auto field=g.textField("query","搜索");
    auto items=g.keyedList("items");
    auto filter=g.modelFilter("filter");
    auto position=g.modelPosition("position");
    g.wire(model,filter.items);
    g.wire(field.value,filter.query);
    g.wire(filter.out,items.items);
    g.wire(filter.out,position.items);
    g.wire(position.first,items.first);
    g.wire(items.scroll,position.scroll);
    g.update(480,640);
    g.route(CTG_TAB);

    constexpr int warmup=2, passes=30;
    struct Sample {
        std::string_view query;
        int matches;
        std::array<int64_t,passes> micros{};
    };
    Sample cases[]={
        {"行",count},{"号",count},{"行号 #",count},
        {"4",count==100000 ? 40951 : 468559},
        {"42",count==100000 ? 3970 : 49401},
        {"421",count==100000 ? 300 : 3999},
        {"无结果",0},{"",count}
    };
    for (int i=-warmup;i<passes;++i) {
        for (auto& sample:cases) {
            auto start=Clock::now();
            g.editText(Edit::SelectAll);
            if (sample.query.empty()) g.editText(Edit::Backspace);
            else g.editText(Edit::Insert,sample.query);
            g.update(480,640);
            auto time=elapsed(start);
            if (g.needsUpdate() || g.read(position.first)!=0 ||
                g.read(position.count)!=sample.matches || g.modelSize(filter.out)!=size_t(sample.matches))
                throw std::runtime_error("unexpected search result");
            if (i>=0) sample.micros[i]=time;
        }
    }
    std::cout<<"query\tmatches\tp50_us\tp95_us\n";
    for (auto& sample:cases) {
        auto& times=sample.micros;
        std::sort(times.begin(),times.end());
        std::cout<<'"'<<sample.query<<"\"\t"<<sample.matches<<'\t'
                 <<times[passes/2-1]<<'\t'<<times[(passes*95+99)/100-1]<<'\n';
    }
}
}

int main() try {
    bench(100000);
    bench(1000000);
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
