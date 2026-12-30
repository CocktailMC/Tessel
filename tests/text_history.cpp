#include "access_text.hpp"
#include "editor.hpp"
#include <iostream>

using namespace tessel;
using enum EditKind;
#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(#__VA_ARGS__); } while(false)

namespace {
struct Clipboard final : TextClipboard {
    std::string value;
    int calls=0;
    std::string readText() override { ++calls; return value; }
    bool writeText(const std::string& text) override { ++calls; value=text; return true; }
};
struct Form {
    Graph g;
    Column ui{g};
    TextField query=ui.textField("q","搜索","A中🍵Z");
    std::vector<std::string> inserts;
    bool fail=false;
    int filters=0;
    Form() {
        auto filter=g.map<std::string,int>("filter",[this](const std::string& text){
            if (fail) throw std::runtime_error("test failure");
            ++filters;
            return int(text.size());
        });
        g.wire(query.value,filter.in);
        g.wire(query.inserted,g.effect<std::string>("log",[this](auto text){ inserts.push_back(text); }));
    }
    const RowSnapshot& update() { return ui.update(240,120).rows.at(0); }
};

void selectionAndReplay() {
    Form f;
    auto& ui=f.ui;
    ui.record(true);
    f.update();
    CHECK(!ui.editText({Undo}) && !ui.editText({Redo}));
    ui.route({InputKind::Tab});
    CHECK(ui.editText({Place,{},3}) && ui.editText({Place,{},1,0,true}));
    CHECK(ui.editText({Compose,"lan"}));
    CHECK(!ui.editText({Undo}) && !ui.editText({Redo}));
    CHECK(ui.editText({Insert,"蓝"}));
    CHECK(f.update().text=="A蓝Z" && f.filters==2);
    CHECK(ui.editText({Home}) && ui.editText({Undo}));
    CHECK(f.update().editor==TextView{3,1} && f.g.read(f.query.value)=="A中🍵Z");
    CHECK(ui.editText({Left}) && ui.editText({Redo}));
    CHECK(f.update().editor==TextView{2,2} && f.g.read(f.query.value)=="A蓝Z");
    CHECK(ui.editText({Undo}) && ui.editText({Redo}));
    CHECK(f.update().text=="A蓝Z" && f.filters==4);
    CHECK(f.inserts==std::vector<std::string>{"蓝"});
    CHECK(ui.editText({Undo}) && ui.editText({Insert,"新"}) && ui.editText({Redo}));
    CHECK(f.update().text=="A新Z" && f.filters==5);
    auto tape=f.g.stopRecording();
    CHECK(tape.find("text 16 ")!=tape.npos && tape.find("text 17 ")!=tape.npos);
    Form replay;
    replay.ui.replay(tape);
    CHECK(replay.inserts.empty() && replay.ui.inspect(true)==ui.inspect(true));
    CHECK(replay.ui.editText({Undo}) && replay.update().editor==TextView{3,1});
    CHECK(replay.g.read(replay.query.value)=="A中🍵Z");
    Form invalid;
    tape.replace(tape.find("text 16 "),8,"text 15 ");
    try { invalid.ui.replay(tape); throw std::runtime_error("reserved edit accepted"); }
    catch (const std::invalid_argument&) {}
    CHECK(invalid.g.frame()==0);
}

void clipboardAndRollback() {
    Form f;
    Clipboard clipboard;
    auto& ui=f.ui;
    f.update();
    ui.route({InputKind::Tab});
    CHECK(ui.editText({SelectAll}) && ui.clipboard(ClipboardAction::Cut,clipboard));
    CHECK(f.update().text.empty() && clipboard.value=="A中🍵Z");
    CHECK(ui.editText({Undo}) && ui.clipboard(ClipboardAction::Copy,clipboard));
    CHECK(clipboard.value=="A中🍵Z" && clipboard.calls==2);
    f.g.discardInputs();
    CHECK(f.update().text.empty());
    CHECK(ui.editText({Undo}));
    f.fail=true;
    try { f.update(); throw std::runtime_error("failed tick committed"); }
    catch (const std::runtime_error& e) { CHECK(std::string_view(e.what())=="test failure"); }
    CHECK(f.g.pending() && f.g.read(f.query.value).empty());
    f.fail=false;
    CHECK(f.update().editor==TextView{0,4});
    CHECK(ui.editText({Redo}) && f.update().text.empty());
    clipboard.value="另一个";
    CHECK(ui.clipboard(ClipboardAction::Paste,clipboard) && ui.editText({Undo}));
    CHECK(f.update().text.empty());
    clipboard.value="changed";
    CHECK(ui.editText({Redo}) && f.update().text=="另一个");
    CHECK(clipboard.calls==3 && f.inserts==std::vector<std::string>{"另一个"});
}

void scopesAndAccessibility() {
    Graph g;
    Column ui(g);
    auto mount=[&]{ return ui.mount("dialog",[](Graph& graph,Column& column){
        return graph.expose(column.textField("input","Dialog","甲🍵").value);
    }); };
    auto main=ui.textField("main","Main","root");
    auto dialog=mount();
    ui.record();
    auto id=ui.update(320,240).rows[1].id;
    ui.route({InputKind::Tab});
    CHECK(ui.editText({Insert,"private"}));
    ui.pushFocus(dialog.scope);
    CHECK(detail::replaceAccessibleRange(ui,id,1,2,"蓝"));
    ui.update(320,240);
    CHECK(g.read(dialog.ports)=="甲蓝");
    CHECK(ui.editText({Undo}));
    CHECK(ui.update(320,240).rows[1].editor==TextView{1,2});
    CHECK(g.read(dialog.ports)=="甲🍵" && g.read(main.value)=="rootprivate");
    ui.popFocus();
    CHECK(ui.editText({Undo}));
    ui.update(320,240);
    CHECK(g.read(main.value)=="root");
    CHECK(g.stopRecording().find("private")==std::string::npos);
    CHECK(ui.inspect(true).find("private")==std::string::npos);
    ui.edit([&]{ g.unmount(dialog.scope); dialog=mount(); });
    ui.update(320,240);
    ui.pushFocus(dialog.scope);
    CHECK(ui.editText({Redo}));
    ui.update(320,240);
    CHECK(g.read(dialog.ports)=="甲🍵" && !ui.focus(id));
}

void limits() {
    detail::Editor e("");
    auto edit=[&](TextEdit event) { e=detail::reduceEdit(std::move(e),event); };
    for (int i=0;i<130;++i) edit({Insert,"🍵"});
    for (int i=0;i<130;++i) edit({Undo});
    CHECK(e.value=="🍵🍵" && e.length==2);
    edit({Home});
    edit({Backspace}); // no change, preserve redo
    edit({SelectAll});
    edit({Insert,"🍵🍵"});
    edit({Redo});
    CHECK(e.value=="🍵🍵🍵" && e.caret==3);

    constexpr std::size_t mib=1024*1024;
    e=detail::Editor("");
    edit({Insert,"a"});
    edit({Insert,std::string(mib,'b')});
    edit({Insert,std::string(mib,'c')});
    edit({Undo});
    edit({Undo});
    edit({Undo});
    CHECK(e.value=="a"); // only the two MiB-sized inserts fit
    edit({Redo});
    edit({SelectAll});
    edit({Insert,std::string(mib,'d')}); // replacement exceeds the budget by one byte
    CHECK(!e.history);
    edit({Undo});
    edit({Redo});
    CHECK(e.value==std::string(mib,'d'));
    edit({Backspace});
    edit({Undo});
    CHECK(e.length==int(mib) && e.value.back()=='d');
}
}

int main() try {
    selectionAndReplay();
    clipboardAndRollback();
    scopesAndAccessibility();
    limits();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
