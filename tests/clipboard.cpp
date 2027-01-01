#include <tessel/paint.hpp>
#include <algorithm>
#include <iostream>

using namespace tessel;
using enum ClipboardAction;
using enum EditKind;
#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(#__VA_ARGS__); } while(false)

namespace {
struct Memory final : TextClipboard {
    std::string value="untouched";
    int reads=0,writes=0;
    bool writable=true;
    std::string readText() override { ++reads; return value; }
    bool writeText(const std::string& text) override {
        ++writes;
        if (writable) value=text;
        return writable;
    }
};

struct App {
    Graph g;
    Column ui{g};
    TextField field=ui.textField("search","搜索");
    std::vector<std::string> inserted;
    int filters=0;
    App() {
        auto count=g.map<std::string,int>("size",[this](const std::string& s) {
            ++filters;
            return int(s.size());
        });
        g.wire(field.value,count.in);
        g.wire(field.inserted,g.effect<std::string>("log",[this](auto s){ inserted.push_back(s); }));
    }
    const RowSnapshot& update() { return ui.update(210,120).rows.at(0); }
};

void batchAndReplay() {
    App a;
    Memory clip;
    auto& ui=a.ui;
    ui.record(true);
    a.update();
    CHECK(!ui.clipboard(Paste,clip) && !clip.reads);
    ui.route({InputKind::Tab});
    CHECK(!ui.clipboard(Copy,clip) && !ui.clipboard(Cut,clip) && !clip.writes);
    CHECK(ui.editText({Insert,"前中🍵尾"}));
    CHECK(ui.editText({Place,{},3}));
    CHECK(ui.editText({Place,{},1,0,true}));
    CHECK(ui.clipboard(Copy,clip) && clip.value=="中🍵");
    CHECK(ui.clipboard(Cut,clip) && clip.writes==2);
    CHECK(!ui.clipboard(Cut,clip) && clip.writes==2);
    CHECK(a.g.frame()==0 && a.filters==1 && a.g.read(a.field.value).empty());
    CHECK(a.update().text=="前尾" && ui.focusedField()->editor->caret==1);
    CHECK(a.filters==2 && a.inserted==std::vector<std::string>{"前中🍵尾"});

    CHECK(ui.clipboard(Paste,clip));
    CHECK(ui.editText({SelectAll}) && ui.clipboard(Copy,clip));
    CHECK(clip.value=="前中🍵尾");
    CHECK(ui.clipboard(Paste,clip));
    CHECK(a.update().text=="前中🍵尾" && a.filters==3);
    CHECK(a.inserted==std::vector<std::string>{"前中🍵尾","中🍵","前中🍵尾"});
    CHECK(!ui.pending());
    CHECK(ui.editText({SelectAll}));
    a.g.tick(); // A published snapshot can lag behind an independent tick.
    CHECK(ui.clipboard(Cut,clip) && clip.value=="前中🍵尾");
    a.g.discardInputs();
    CHECK(ui.clipboard(Copy,clip) && clip.value=="前中🍵尾");
    a.update();
    auto tape=a.g.stopRecording();
    auto writes=clip.writes,reads=clip.reads;
    clip.value="changed since recording";
    App b;
    b.ui.replay(tape);
    CHECK(ui.inspect(true)==b.ui.inspect(true) && b.inserted.empty());
    CHECK(clip.value=="changed since recording" && writes==clip.writes && reads==clip.reads);
}

void failureAndFocus() {
    App a;
    Memory clip;
    auto& ui=a.ui;
    auto other=ui.mount("dialog",[](Graph& g,Column& view) {
        return g.expose(view.textField("inner","查找","另一个").value);
    });
    auto id=ui.update(320,210).rows[0].id;
    CHECK(ui.focus(id));
    CHECK(ui.editText({Insert,"保留"}) && ui.editText({SelectAll}));
    CHECK(ui.editText({Compose,"ni"}));
    CHECK(!ui.clipboard(Copy,clip) && !ui.clipboard(Cut,clip) && !ui.clipboard(Paste,clip));
    CHECK(!clip.reads && !clip.writes);
    CHECK(ui.update(320,210).rows[0].editor->preedit=="ni");
    ui.route({InputKind::Cancel});
    clip.writable=false;
    CHECK(!ui.clipboard(Cut,clip) && clip.writes==1 && clip.value=="untouched");
    for (auto bad : {std::string{},std::string("a\nb"),std::string("a\tb"),std::string("\xf0\x80"),
                     std::string("a\0b",3),std::string("中\u2028文")}) {
        clip.value=bad;
        CHECK(!ui.clipboard(Paste,clip));
    }
    CHECK(!a.g.pending() && a.g.read(a.field.value)=="保留");
    clip.writable=true;
    CHECK(ui.clipboard(Copy,clip) && clip.value=="保留");
    ui.pushFocus(other.scope);
    CHECK(!ui.clipboard(Cut,clip));
    CHECK(ui.editText({SelectAll}) && ui.clipboard(Cut,clip) && clip.value=="另一个");
    ui.edit([&]{a.g.unmount(other.scope);});
    CHECK(ui.clipboard(Copy,clip) && clip.value=="保留");
    ui.route({InputKind::Blur});
    CHECK(!ui.clipboard(Paste,clip) && !ui.clipboard(Cut,clip));
}

void pendingSegments() {
    App a;
    Memory clip;
    auto& ui=a.ui;
    ui.record(true);
    a.update();
    ui.route({InputKind::Tab});
    clip.value="Docs/设计🍵.md";
    CHECK(ui.clipboard(Paste,clip));
    CHECK(ui.editText({SegmentLeft}) && ui.editText({SegmentLeft}));
    CHECK(ui.editText({SegmentRight,{},-1,0,true}));
    CHECK(ui.clipboard(Copy,clip) && clip.value=="设计🍵");
    CHECK(ui.editText({Insert,"新"}) && ui.editText({Undo}));
    CHECK(ui.clipboard(Copy,clip) && clip.value=="设计🍵");
    CHECK(ui.editText({Redo}) && ui.editText({SegmentRight}));
    CHECK(ui.editText({SegmentLeft,{},-1,0,true}));
    CHECK(ui.clipboard(Copy,clip) && clip.value=="md");
    CHECK(a.g.frame()==0 && a.inserted.empty());
    CHECK(a.update().editor==TextView{9,7});
    CHECK(a.g.read(a.field.value)=="Docs/新.md" && a.filters==2);
    CHECK(a.inserted==std::vector<std::string>{"Docs/设计🍵.md","新"});
    App copy;
    copy.ui.replay(a.g.stopRecording());
    CHECK(copy.ui.inspect(true)==ui.inspect(true) && copy.inserted.empty());
}

void rewiredSelection() {
    App a;
    Memory clip;
    a.update();
    a.ui.route({InputKind::Tab});
    CHECK(a.ui.editText({Insert,"内容"}));
    a.update();
    auto& log=a.g.trace();
    auto wire=std::ranges::find(log,"search/state.in",&Delivery::to);
    CHECK(wire!=log.end());
    CHECK(a.ui.editText({SelectAll}));
    // A selection sent before a new wire existed cannot reach that wire.
    auto serial=a.g.rewire(a.g.revision(),wire->wire,"search/edit.out",Policy::Immediate);
    CHECK(!a.ui.clipboard(Cut,clip) && !clip.writes);
    CHECK(a.update().text=="内容");
    CHECK(a.ui.editText({SelectAll}) && a.ui.clipboard(Copy,clip));
    CHECK(clip.value=="内容");
    a.g.rewire(a.g.revision(),serial,"search/edit.out",Policy::Deferred);
    CHECK(!a.ui.editText({SegmentLeft}));
    CHECK(!a.ui.clipboard(Paste,clip) && !clip.reads);
}

void resultRows() {
    using enum InputKind;
    using Index=std::int64_t;
    Graph g;
    Column ui(g,{0,0});
    Memory clip;
    auto query=ui.textField("query","查询","",{20});
    auto list=ui.keyedList("items",{20},2,"（空行）");
    std::string label="根/"+std::string(65536,'x')+"/末尾🍵.md";
    auto model=g.source("data",ListModel({{1,""},{0,"（空行）"},{9,"重复"},{UINT32_MAX,label}}));
    auto offset=g.fold<Index>("position",Index{0},std::plus<Index>{});
    auto selected=g.fold<Index>("selection",Index{-1},[](Index,Index key){return key;});
    g.wire(model,list.items);
    g.wire(list.scroll,offset.in);
    g.wire(offset.value,list.first);
    g.wire(list.activate,selected.in);
    auto update=[&]() -> const Snapshot& {return ui.update(360,60);};
    update();
    ui.route({Tab});
    CHECK(ui.editText({Insert,"搜索"}) && ui.editText({SelectAll}));
    ui.route({ArrowDown});
    CHECK(!ui.clipboard(Copy,clip)); // The new result focus has not resolved yet.
    CHECK(update().rows[1].focused);
    CHECK(!ui.clipboard(Copy,clip) && !clip.writes); // Empty source, visible placeholder.
    ui.route({ArrowDown});
    CHECK(ui.clipboard(Copy,clip) && clip.value=="（空行）"); // A literal label.
    ui.route({ListEnd});
    CHECK(!ui.clipboard(Copy,clip) && clip.writes==1);
    auto page=update();
    CHECK(page.rows.back().focused && page.rows.back().name==label);
    CHECK(ui.clipboard(Copy,clip) && clip.value==label);
    CHECK(!ui.clipboard(Cut,clip) && !ui.clipboard(Paste,clip) && !clip.reads);
    CHECK(!g.pending() && g.read(selected.value)==-1 && g.read(query.value)=="搜索");
    auto image=svg(page);
    CHECK(image.size()<4096 && image.find("…")!=std::string::npos && image.find("末尾🍵.md")!=std::string::npos);
    g.set(model,ListModel({{1,""},{0,"（空行）"},{UINT32_MAX,"改名"},{9,"重复"}}));
    g.tick();
    CHECK(ui.clipboard(Copy,clip) && clip.value==label); // Still showing the published page.
    CHECK(update().rows[1].focused && ui.clipboard(Copy,clip) && clip.value=="改名");
    CHECK(svg(page)==image);
    clip.writable=false;
    CHECK(!ui.clipboard(Copy,clip) && !g.pending());
    clip.writable=true;
    g.set(model,ListModel({{1,""},{0,"（空行）"},{9,"重复"}}));
    update();
    CHECK(!ui.clipboard(Copy,clip) && clip.value=="改名");
}

void virtualRows() {
    Graph g;
    Column ui(g,{0,0});
    Memory clip;
    int generated=0;
    auto list=ui.virtualList("rows",1'000'000,[&](auto i) {
        ++generated;
        return "编号"+std::to_string(i);
    },{20},2);
    g.wire(g.source<std::int64_t>("first",456),list.first);
    ui.update(240,40);
    ui.route({InputKind::Tab});
    CHECK(ui.clipboard(Copy,clip) && clip.value=="编号456" && generated==2);
    ui.route({InputKind::Blur});
    CHECK(!ui.clipboard(Copy,clip) && !g.pending());
}

void longText() {
    App a;
    Memory clip;
    a.ui.record();
    a.update();
    a.ui.route({InputKind::Tab});
    clip.value=std::string(TextClipboard::pasteLimit-7,'x')+"中🍵";
    CHECK(a.ui.clipboard(Paste,clip));
    clip.value="!";
    CHECK(!a.ui.clipboard(Paste,clip));
    CHECK(a.update().text.size()==TextClipboard::pasteLimit);
    CHECK(svg(a.ui.snapshot()).find("中🍵</text>")!=std::string::npos);
    CHECK(a.ui.editText({Left,{},-1,0,true}) && a.ui.clipboard(Copy,clip));
    CHECK(clip.value=="🍵");
    clip.value="界é"; // five bytes cannot replace four at the limit
    CHECK(!a.ui.clipboard(Paste,clip));
    CHECK(a.ui.clipboard(Cut,clip) && clip.value=="🍵");
    CHECK(a.update().text.ends_with("x中"));
    CHECK(a.ui.editText({Undo}) && a.ui.clipboard(Copy,clip) && clip.value=="🍵");
    CHECK(a.ui.editText({Redo}) && a.ui.clipboard(Paste,clip));
    CHECK(a.update().text.ends_with("x中🍵") && a.g.read(a.field.value).size()==TextClipboard::pasteLimit);
    CHECK(a.ui.editText({SelectAll}));
    clip.value=std::string(TextClipboard::pasteLimit+1,'x');
    CHECK(!a.ui.clipboard(Paste,clip));
    clip.value="clipboard-private";
    CHECK(a.ui.clipboard(Paste,clip) && a.update().text==clip.value);
    CHECK(a.g.stopRecording().find(clip.value)==std::string::npos);
    CHECK(a.ui.inspect().find(clip.value)==std::string::npos);
}
}

int main() try {
    batchAndReplay();
    failureAndFocus();
    pendingSegments();
    rewiredSelection();
    resultRows();
    virtualRows();
    longText();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
