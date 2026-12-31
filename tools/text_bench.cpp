// Measure a long single-line field without a list, platform clipboard or GPU.
#include <tessel/column.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>

namespace {
using namespace tessel;
using enum EditKind;
using Clock=std::chrono::steady_clock;

struct Clipboard final : TextClipboard {
    std::string value;
    std::string readText() override { return value; }
    bool writeText(const std::string& s) override { value=s; return true; }
};

void measure(const std::string& input,int position,const std::string& last) {
    Graph g;
    Column ui(g);
    auto field=ui.textField("query","搜索",input);
    auto update=[&] { ui.update(480,128); };
    auto send=[&](TextEdit edit) {
        if (!ui.editText(std::move(edit))) throw std::runtime_error("edit rejected");
    };
    update();
    ui.route({InputKind::Tab});
    send({Place,{},position});
    update();

    auto sample=[&](const char* operation,auto task) {
        std::array<std::int64_t,30> times{};
        for (int i=-2;i<int(times.size());++i) {
            auto start=Clock::now();
            task();
            auto elapsed=Clock::now()-start;
            if (i>=0) times[i]=std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count();
        }
        std::sort(times.begin(),times.end());
        std::cout<<input.size()<<'\t'<<position<<'\t'<<operation<<'\t'<<times[14]<<'\t'<<times[28]<<'\n';
    };
    sample("edit",[&] {
        send({Backspace});
        update();
        send({Insert,last});
        update();
    });
    if (g.read(field.value)!=input || ui.focusedField()->editor->caret!=position)
        throw std::runtime_error("text or caret mismatch");
    send({Left,{},-1,0,true});
    update();
    Clipboard clipboard;
    sample("copy",[&] {
        if (!ui.clipboard(ClipboardAction::Copy,clipboard) || clipboard.value!=last)
            throw std::runtime_error("selection mismatch");
    });
}
}

int main() try {
    std::cout<<"bytes\tposition\toperation\tp50_us\tp95_us\n";
    for (bool ascii:{true,false}) {
        std::string unit=ascii ? "a" : "日志🍵";
        int pairs=int(1024*1024/(2*unit.size()));
        std::string input;
        for (int i=0;i<2*pairs;++i) input+=unit;
        int middle=pairs*(ascii ? 1 : 3);
        for (int position:{1,middle,2*middle})
            measure(input,position,ascii ? "a" : position==1 ? "日" : "🍵");
    }
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
