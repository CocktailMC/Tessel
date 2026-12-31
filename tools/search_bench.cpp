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

std::string_view editName(Edit edit) {
    switch (edit) {
        case Edit::Insert: return "type";
        case Edit::Backspace: return "backspace";
        case Edit::Undo: return "undo";
        case Edit::Redo: return "redo";
        default: throw std::logic_error("unexpected benchmark command");
    }
}

enum class Mode { List, Panel, History, Paths };

void benchLoad(const char* path) {
    // Time the file source alone. Drop each graph before loading the next
    // one, and report the first pass separately from repeated reads.
    std::array<int64_t,6> times{};
    size_t rows=0;
    for (size_t i=0;i<times.size();++i) {
        Graph g;
        auto start=Clock::now();
        auto data=g.modelFile("data",path);
        times[i]=elapsed(start);
        g.validate();
        auto count=g.modelSize(data);
        if (i && count!=rows) throw std::runtime_error("row count changed between reads");
        rows=count;
    }
    std::sort(times.begin()+1,times.end());
    std::cout<<"rows\tfirst_us\trepeat_p50_us\n"<<rows<<'\t'<<times[0]<<'\t'<<times[3]<<'\n';
}

void benchLong() {
    // Time only the initial filter tick. A fresh graph on each pass
    // prevents the result history from serving the previous query.
    std::cout<<"unit\tlabel_bytes\tquery_bytes\tmatches\tp50_us\n";
    for (std::string_view unit:{"a","日志"}) {
        std::string line;
        while (line.size()+unit.size()<=1024*1024) line+=unit;
        line+='Z';
        for (size_t length:{64,1024,4096,16384}) {
            std::string query;
            while (query.size()+unit.size()<=length) query+=unit;
            for (char last:{'B','Z'}) {
                auto term=query+last;
                size_t expected=last=='Z';
                std::array<int64_t,5> times{};
                for (auto& time:times) {
                    Graph g;
                    auto data=g.modelLines("data",line);
                    auto field=g.textField("query","搜索",term);
                    auto filter=g.modelFilter("filter");
                    g.wire(data,filter.items);
                    g.wire(field.value,filter.query);
                    auto start=Clock::now();
                    g.tick();
                    time=elapsed(start);
                    if (g.modelSize(filter.out)!=expected) throw std::runtime_error("long search mismatch");
                }
                std::sort(times.begin(),times.end());
                std::cout<<unit<<'\t'<<line.size()<<'\t'<<term.size()<<'\t'<<expected<<'\t'<<times[2]<<'\n';
            }
        }
    }
}

void bench(int count,Mode mode) {
    Graph g;
    bool withPanel=mode!=Mode::List;
    bool history=mode==Mode::History;
    auto labelFor=[mode](int i) {
        if (mode!=Mode::Paths) return "行号 #"+std::to_string(i);
        auto base="/home/dev/工作区/Tessel/项目/文档与示例/modules/package-"+std::to_string(i%128);
        if (i%2) return base+"/include/模型/控件_"+std::to_string(i)+".hpp";
        return base+"/src/界面/控件_"+std::to_string(i)+".cpp";
    };
    auto model=[&] {
        std::string lines;
        if (mode==Mode::Paths) lines.reserve(std::size_t(count)*108);
        for (int i=1;i<=count;++i) lines+=labelFor(i)+"\r\n";
        auto start=Clock::now();
        auto data=g.modelLines("data",lines);
        std::cout<<count<<" rows, parse and create source "<<elapsed(start)<<" us\n";
        return data;
    }();
    auto field=g.textField("query","搜索");
    ctg_search_panel_ports panel{};
    // Keep a selection near the end, visible for "42" and hidden for "421".
    auto key=count-58;
    auto label=labelFor(key);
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
        Edit operation=Edit::Insert;
        std::array<int64_t,passes> micros{};
    };
    int four=count==100000 ? 40951 : 468559;
    int pair=count==100000 ? 3970 : 49401;
    int triple=count==100000 ? 300 : 3999;
    std::array<Sample,8> cases{{
        {"行",count},{"号",count},{"行号 #",count},
        {"4",four},{"42",pair},{"421",triple},
        {"无结果",0},{"",count}
    }};
    if (history) cases={{
        {"4",four},{"42",pair},{"421",triple},{"42",pair,Edit::Backspace},
        {"421",triple,Edit::Undo},{"42",pair,Edit::Redo},
        {"4",four,Edit::Backspace},{"",count,Edit::Backspace}
    }};
    // No nonempty query is a prefix of another. Measure cold scans with
    // repeated separators, multibyte text, a suffix and a sparse match.
    if (mode==Mode::Paths) cases={{
        {"/src/",count/2},{"/include/",count/2},{"/test/",0},{"控件",count},
        {"文件",0},{".cpp",count/2},{"42.cpp",count/100},{"",count}
    }};
    for (int i=-warmup;i<passes;++i) {
        for (auto& sample:cases) {
            auto start=Clock::now();
            if (history) {
                // Type one digit per frame, then revisit prefixes. Finish
                // each pass with an empty query so the next one starts cold.
                std::string_view input;
                if (sample.operation==Edit::Insert) input=sample.query.substr(sample.query.size()-1);
                if (!g.editText(sample.operation,input)) throw std::runtime_error("unhandled edit");
            } else {
                g.editText(Edit::SelectAll);
                if (sample.query.empty()) g.editText(Edit::Backspace);
                else g.editText(Edit::Insert,sample.query);
            }
            g.update(480,640);
            auto time=elapsed(start);
            if (g.needsUpdate() || g.read(field.value)!=sample.query || g.read(position.first)!=0 ||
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
    if (history) std::cout<<"edit\t";
    std::cout<<"query\tmatches\tp50_us\tp95_us\n";
    for (auto& sample:cases) {
        auto& times=sample.micros;
        std::sort(times.begin(),times.end());
        if (history) std::cout<<editName(sample.operation)<<'\t';
        std::cout<<'"'<<sample.query<<"\"\t"<<sample.matches<<'\t'
                 <<times[passes/2-1]<<'\t'<<times[(passes*95+99)/100-1]<<'\n';
    }
}
}

int main(int argc,char** argv) try {
    if (argc==2 && std::string_view(argv[1])=="--long") {
        benchLong();
        return 0;
    }
    if (argc==3 && std::string_view(argv[1])=="--load") {
        benchLoad(argv[2]);
        return 0;
    }
    Mode mode=Mode::List;
    if (argc==2 && std::string_view(argv[1])=="--panel") mode=Mode::Panel;
    else if (argc==2 && std::string_view(argv[1])=="--history") mode=Mode::History;
    else if (argc==2 && std::string_view(argv[1])=="--paths") mode=Mode::Paths;
    else if (argc!=1) throw std::invalid_argument("search_bench [--panel|--history|--paths|--long|--load FILE]");
    bench(100000,mode);
    bench(1000000,mode);
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
