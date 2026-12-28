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

void bench(int count,bool withPanel) {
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
    ctg_search_panel_ports panel{};
    // Keep a selection near the end, visible for "42" and hidden for "421".
    auto key=count-58;
    auto label="行号 #"+std::to_string(key);
    if (withPanel) {
        panel=g.searchPanel("items");
        g.wire(model,panel.source);
        g.wire(g.source("selected",key),panel.selected);
    }
    auto items=withPanel ? panel.list : g.keyedList("items");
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
            if (withPanel) {
                auto visible=label.find(sample.query)!=std::string::npos;
                auto expected="已选第 "+std::to_string(key)+" 行"+(visible ? "" : "（不在结果中）")+"    "+label;
                if (g.read(panel.selection)!=expected) throw std::runtime_error("selection drift");
            }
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

int main(int argc,char** argv) try {
    bool panel=argc==2 && std::string_view(argv[1])=="--panel";
    if (argc!=1 && !panel) throw std::invalid_argument("search_bench [--panel]");
    bench(100000,panel);
    bench(1000000,panel);
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
