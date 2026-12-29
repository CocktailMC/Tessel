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
    CHECK(!a.ui.clipboard(Paste,clip) && !clip.reads);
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
    rewiredSelection();
    longText();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
