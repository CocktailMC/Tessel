// Measure a long single-line field without a list, platform clipboard or GPU.
#include <tessel/column.hpp>
#include "access_text.hpp"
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

void sample(std::size_t bytes,int position,const char* operation,auto task) {
    std::array<std::int64_t,30> times{};
    for (int i=-2;i<int(times.size());++i) {
        auto start=Clock::now();
        task();
        auto elapsed=Clock::now()-start;
        if (i>=0) times[i]=std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count();
    }
    std::sort(times.begin(),times.end());
    std::cout<<bytes<<'\t'<<position<<'\t'<<operation<<'\t'<<times[14]<<'\t'<<times[28]<<'\n';
}

void measureChange(const std::string& input,int position,std::size_t byte) {
    RowSnapshot row{};
    row.editor=TextView{};
    row.text=input;
    row.text.insert(byte,"表");
    detail::AccessibleText before(row);
    row.text.replace(byte,std::string_view("表").size(),"示");
    detail::AccessibleText after(row);
    sample(row.text.size(),position,"change",[&] {
        auto change=after.changeFrom(before);
        if (change.start!=position || change.oldEnd!=position+1 || change.newEnd!=position+1 ||
            change.fragment(before.value)!="表" || change.fragment(after.value)!="示")
            throw std::runtime_error("text change mismatch");
    });
}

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

    sample(input.size(),position,"edit",[&] {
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
    sample(input.size(),position,"copy",[&] {
        if (!ui.clipboard(ClipboardAction::Copy,clipboard) || clipboard.value!=last)
            throw std::runtime_error("selection mismatch");
    });
}
}

int main(int argc,char** argv) try {
    if (argc>2 || (argc==2 && std::string_view(argv[1])!="--changes"))
        throw std::invalid_argument("usage: text_bench [--changes]");
    std::cout<<"bytes\tposition\toperation\tp50_us\tp95_us\n";
    for (bool ascii:{true,false}) {
        std::string unit=ascii ? "a" : "日志🍵";
        int pairs=int(1024*1024/(2*unit.size()));
        std::string input;
        for (int i=0;i<2*pairs;++i) input+=unit;
        int middle=pairs*(ascii ? 1 : 3);
        if (argc==2) {
            measureChange(input,0,0);
            measureChange(input,middle,input.size()/2);
            measureChange(input,2*middle,input.size());
            continue;
        }
        for (int position:{1,middle,2*middle})
            measure(input,position,ascii ? "a" : position==1 ? "日" : "🍵");
    }
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
