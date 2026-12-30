#include <tessel/paint.hpp>
#include "editor.hpp"
#include <iostream>

using namespace tessel;
using enum InputKind;
using enum EditKind;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while(false)
template<class F> void reject(F f) {
    try { f(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("invalid text accepted");
}

struct Search {
    Graph g;
    Column ui{g,{0,0}};
    TextField query=ui.textField("query","搜索");
    Counter submits=g.counter("submits");
    int filters=0;
    std::vector<std::string> chunks;
    Search() {
        ListModel colors({{8,"红色"},{42,"浅蓝"},{2,"深蓝"}});
        auto hits=g.map<std::string,ListModel>("hits",[this,colors](const std::string& pattern) {
            ++filters;
            return colors.filter([&](const auto& item){return item.label.find(pattern)!=std::string::npos;});
        });
        auto list=ui.keyedList("items");
        g.wire(query.value,hits.in);
        g.wire(hits.out,list.items);
        g.wire(g.source<std::int64_t>("offset",0),list.first);
        g.wire(query.submit,submits.inc);
        auto log=g.effect<std::string>("chunks",[this](auto s){chunks.push_back(s);});
        g.wire(query.inserted,log);
    }
    const Snapshot& update(int w=300) { return ui.update(w,200); }
};

void composition() {
    Search s;
    auto& ui=s.ui;
    ui.record(true);
    auto start=s.update();
    CHECK(start.rows.size()==4 && s.filters==1);
    CHECK(!ui.editText({Insert,"ignored"}) && !ui.invoke("query"));
    ui.route({Tab});
    CHECK(ui.focusedField() && ui.editText({Compose,"lan",1,99}));
    CHECK(!ui.editText({Backspace}));
    ui.route({Enter});
    ui.route({Space});
    auto preedit=s.update();
    auto& row=preedit.rows.at(0);
    CHECK(row.focused && row.editor && row.editor->preedit=="lan");
    CHECK(row.editor->start==1 && row.editor->length==2 && row.text.empty());
    CHECK(preedit.rows.size()==4 && s.filters==1 && s.chunks.empty() && s.g.read(s.submits.value)==0);
    CHECK(svg(preedit).find(">lan</text>")!=std::string::npos);
    CHECK(ui.inspect().find("lan")==std::string::npos);
    CHECK(ui.editText({Compose,"蓝",-1,-1}));
    CHECK(s.update().rows[0].editor->start==1);
    CHECK(ui.editText({Compose,""}));
    CHECK(ui.editText({Insert,"蓝"}));
    ui.route({Enter});
    ui.route({Enter,0,0,false,true});
    auto result=s.update();
    CHECK(result.rows.size()==3 && result.rows[1].key=="items/42");
    CHECK(s.g.read(s.query.value)=="蓝" && s.filters==2);
    CHECK(s.g.read(s.submits.value)==1 && s.chunks==std::vector<std::string>{"蓝"});
    CHECK(preedit.rows[0].editor->preedit=="lan" && result.rows[0].editor->preedit.empty());
    CHECK(ui.editText({SelectAll}));
    CHECK(ui.editText({Insert,"浅"}));
    CHECK(ui.editText({Insert,"蓝"}));
    auto last=s.update();
    CHECK(last.rows.size()==2 && s.filters==3 && s.g.read(s.query.value)=="浅蓝");
    CHECK((s.chunks==std::vector<std::string>{"蓝","浅","蓝"}));
    auto tape=s.g.stopRecording();
    Search replay;
    auto bad=tape;
    auto pos=bad.find("3:lan");
    CHECK(pos!=std::string::npos);
    bad[pos+2]=char(0xff);
    reject([&]{replay.ui.replay(bad);});
    CHECK(replay.g.frame()==0 && replay.ui.snapshot().rows.empty());
    replay.ui.replay(tape);
    CHECK(replay.chunks.empty() && replay.ui.inspect(true)==ui.inspect(true));
    CHECK(svg(replay.ui.snapshot())==svg(last));
}

void editing() {
    Search s;
    auto& ui=s.ui;
    s.update();
    ui.route({Down,20,15});
    CHECK(ui.focusedField() && !ui.captured());
    ui.route({Up,20,15});
    CHECK(ui.editText({Insert,"A中🍵Z"}));
    s.update();
    CHECK(ui.focusedField()->editor->caret==4);
    CHECK(ui.editText({Left}));
    CHECK(ui.editText({Backspace}));
    s.update();
    CHECK(s.g.read(s.query.value)=="A中Z" && ui.focusedField()->editor->caret==2);
    CHECK(ui.editText({Home}));
    CHECK(ui.editText({Right,{},-1,0,true}));
    CHECK(ui.editText({Right,{},-1,0,true}));
    s.update();
    CHECK(ui.focusedField()->editor->anchor==0 && ui.focusedField()->editor->caret==2);
    CHECK(ui.editText({Compose,"新",0,1}));
    CHECK(svg(s.update()).find(">新Z</text>")!=std::string::npos);
    ui.route({Cancel});
    CHECK(s.update().rows[0].text=="A中Z");
    CHECK(ui.editText({Insert,"&"}));
    CHECK(svg(s.update()).find("&amp;Z")!=std::string::npos);
    CHECK(ui.editText({DeleteForward}));
    CHECK(ui.editText({Place,{},0}));
    CHECK(ui.editText({Insert,"🍵"}));
    CHECK(s.update().rows[0].text=="🍵&");
    CHECK(ui.editText({End}));
    CHECK(ui.editText({Insert,"abcdefghijklmnopqrstuvwxyz"}));
    auto narrow=svg(s.update(68));
    CHECK(narrow.find("z</text>")!=std::string::npos && narrow.find("abc")==std::string::npos);
    CHECK(ui.editText({SelectAll}) && ui.editText({Backspace}));
    CHECK(s.update().rows[0].text.empty());
    CHECK(ui.editText({Compose,"abc"}));
    ui.route({Tab});
    CHECK(!ui.focusedField() && !ui.editText({Insert,"ignored"}));
    ui.route({Tab,0,0,true});
    CHECK(s.update().rows[0].editor->preedit.empty());
    CHECK(ui.editText({Compose,"abc"}));
    ui.route({Blur});
    CHECK(!ui.focusedField() && s.update().rows[0].editor->preedit.empty());
}

void singleLine() {
    auto fixed=[](int,char32_t,char32_t) {return 10;};
    CHECK(detail::fitLine("AB中🍵xyz",70,16,fixed)=="AB中🍵xyz");
    CHECK(detail::fitLine("AB中🍵xyz",60,16,fixed)=="AB中…yz");
    CHECK(detail::fitLine("🍵中文名🍵",30,16,fixed)=="🍵…🍵");
    CHECK(detail::fitLine("abc",10,16,fixed)=="…");
    CHECK(detail::fitLine("abc",9,16,fixed).empty());
    CHECK(detail::fitLine("",9,16,fixed).empty());
    CHECK(detail::fitLine("a\nb",100,16,fixed)=="a…b");
    CHECK(detail::fitLine("a\xff",100,16,fixed)=="a…");
    // Both pairs touching the ellipsis must fit, not just isolated advances.
    auto kern=[](int,char32_t a,char32_t b) {
        if (a==U'…' && b==U'z') return 13;
        if (a==U'B' && b==U'…') return 14;
        return 10;
    };
    CHECK(detail::fitLine("ABCxyz",43,16,kern)=="A…z");
    int calls=0;
    auto tiny=[&](int,char32_t,char32_t) {++calls; return 0;};
    auto line=detail::fitLine("根"+std::string(1024*1024,'x')+"尾",64,16,tiny);
    CHECK(calls<256 && line.starts_with("根") && line.ends_with("尾") && line.find("…")!=line.npos);
}

void measuredViewport() {
    RowSnapshot row{};
    row.bounds={0,0,44,42}; // 22px after padding and caret
    row.pixels=16;
    row.text="A中🍵Z";
    row.focused=true;
    row.editor=TextView{1,3};
    auto measure=[](int,char32_t before,char32_t cp) {
        if (cp==U'🍵') return before ? 10 : 14;
        if (cp<128) return 5;
        return before ? 9 : 12;
    };
    auto line=detail::layoutField(row,measure);
    CHECK(line.first==1 && line.visible=="中🍵");
    CHECK(line.x(0)==10 && line.x(1)==10 && line.x(2)==22 && line.x(3)==32);
    CHECK(line.hit(15)==1 && line.hit(16)==2 && line.hit(27)==3);
    row.editor=TextView{3,1};
    CHECK(detail::layoutField(row,measure).visible=="中🍵");
    row.editor=TextView{4,0};
    CHECK(detail::layoutField(row,measure).visible=="A中");
    row.editor=TextView{3,1,"字🍵",2,0};
    line=detail::layoutField(row,measure);
    CHECK(line.visible=="字🍵" && line.begin==1 && line.end==3 && line.caret==3);
    row.editor=TextView{4,4};
    row.focused=false;
    CHECK(detail::layoutField(row,measure).visible=="A中");
    row.bounds.w=23;
    row.focused=true;
    line=detail::layoutField(row,measure);
    CHECK(line.visible.empty() && line.first==4 && line.hit(0)==4);
}

void pointer(Column& ui,Input in) {
    detail::TextDrag::route(ui,in,[](int,char32_t,char32_t){ return 10; });
}

void dragSelection() {
    struct Panel {
        Graph g;
        Column ui{g,{0,0}};
        TextField field=ui.textField("q","Query","A中🍵Z");
        Counter clicks=g.counter("clicks");
        int filters=0;
        Panel() {
            auto length=g.map<std::string,int>("size",[this](const std::string& value){
                ++filters;
                return int(value.size());
            });
            g.wire(field.value,length.in);
            g.wire(ui.button("apply","Apply").activate,clicks.inc);
        }
        const RowSnapshot& update() { return ui.update(200,160).rows[0]; }
    } app;
    struct Clipboard final : TextClipboard {
        std::string text;
        std::string readText() override { return text; }
        bool writeText(const std::string& s) override { text=s; return true; }
    } clip;
    auto& ui=app.ui;
    ui.record(true);
    app.update();
    pointer(ui,{Down,20,15});
    CHECK(ui.captured() && ui.focusedField());
    pointer(ui,{Move,40,60});
    CHECK((app.update().editor==TextView{1,3}));
    CHECK(ui.captured() && ui.snapshot().rows[1].hovered);
    pointer(ui,{Move,41,60});
    CHECK(!app.g.pending());
    pointer(ui,{Up,40,60});
    CHECK(!ui.captured() && !app.g.pending());
    CHECK(ui.clipboard(ClipboardAction::Copy,clip) && clip.text=="中🍵");
    app.update();
    CHECK(app.filters==1 && app.g.read(app.clicks.value)==0);
    // Shift keeps the original anchor. A release can be the only motion.
    pointer(ui,{Down,40,15,true});
    ui.route({Leave});
    pointer(ui,{Up,-120,60});
    CHECK((app.update().editor==TextView{1,0}));
    pointer(ui,{Down,40,15});
    pointer(ui,{Move,250,15});
    pointer(ui,{Up,20,15});
    CHECK(ui.clipboard(ClipboardAction::Cut,clip) && clip.text=="中🍵");
    CHECK(app.update().text=="AZ" && app.filters==2);
    auto tape=app.g.stopRecording();
    Panel replay;
    replay.ui.replay(tape);
    CHECK(replay.ui.inspect(true)==ui.inspect(true));
    CHECK(svg(ui.snapshot())==svg(replay.ui.snapshot()) && !replay.ui.captured());
}

void dragViewportAndCancellation() {
    Graph g;
    Column ui(g,{0,0});
    auto query=ui.textField("q","Query","ABCDEFGH");
    auto list=ui.virtualList("results",2,[](auto){return "item";});
    ui.bindSearch(query.value,list.activate);
    g.wire(g.source<std::int64_t>("offset",0),list.first);
    auto update=[&] { ui.update(62,160); }; // four visible glyphs
    update();
    ui.route({Tab});
    update();
    pointer(ui,{Down,20,15});
    CHECK(!ui.focusSearch());
    update();
    auto held=detail::TextDrag::held(ui);
    CHECK(held && held->visible=="EFGH" && held->caret==5 && held->anchor==5);
    pointer(ui,{Move,36,60});
    update();
    held=detail::TextDrag::held(ui);
    CHECK(held && held->visible=="EFGH" && held->caret==7 && held->anchor==5);
    pointer(ui,{Up,500,60});
    update();
    CHECK(!ui.captured() && (ui.focusedField()->editor==TextView{5,8}));
    for (auto kind:{Cancel,Tab,Blur}) {
        pointer(ui,{Down,20,15});
        CHECK(ui.captured());
        ui.route({kind});
        CHECK(!ui.captured());
        pointer(ui,{Up,50,15});
        update();
        auto& editor=*ui.snapshot().rows[0].editor;
        CHECK(editor.caret==editor.anchor);
    }
    pointer(ui,{Down,20,15});
    CHECK(ui.captured() && ui.editText({Compose,"ni"}) && !ui.captured());
    pointer(ui,{Down,40,15});
    CHECK(!ui.captured());
    update();
    CHECK(ui.focusedField()->editor->preedit=="ni");
    ui.route({Cancel});
    update();
    pointer(ui,{Down,20,15});
    CHECK(ui.captured() && ui.editText({Home}) && !ui.captured());
    update();
    pointer(ui,{Down,20,15});
    CHECK(ui.captured());
    ui.update(100,160);
    CHECK(!ui.captured());

    Graph nested;
    Column panel(nested,{0,0});
    panel.textField("other","Other");
    auto modal=panel.mount("modal",[](Graph& graph,Column& view){
        return graph.expose(view.textField("item","Item").value);
    });
    panel.update(200,160);
    pointer(panel,{Down,20,15});
    CHECK(panel.captured());
    panel.pushFocus(modal.scope);
    CHECK(!panel.captured());
    panel.update(200,160);
    pointer(panel,{Down,20,60});
    CHECK(panel.captured());
    panel.edit([&]{nested.unmount(modal.scope);});
    CHECK(!panel.captured());
    pointer(panel,{Up,80,15});
    CHECK(panel.update(200,160).rows.at(0).focused);
}

void invalidAndLifecycle() {
    Graph g;
    Column ui(g);
    reject([&]{ui.textField("invalid","bad","broken\n");});
    auto primary=ui.textField("primary","Primary","中文");
    auto child=ui.mount("modal",[](Graph& graph,Column& view) {
        return graph.expose(view.textField("other","Other").value);
    });
    auto first=ui.update(300,240).rows.at(0).id;
    CHECK(ui.focus(first));
    for (auto bad : {std::string("\xc0\xaf"),std::string("\xed\xa0\x80"),std::string("\xe4"),
                     std::string("a\0b",3),std::string("a\nb"),std::string("\xf4\x90\x80\x80")}) {
        reject([&]{ui.editText({Insert,bad});});
        reject([&]{ui.editText({Compose,bad});});
    }
    CHECK(!g.pending());
    CHECK(ui.editText({Compose,"zh"}));
    ui.pushFocus(child.scope);
    CHECK(!ui.focus(first) && ui.editText({Insert,"子"}));
    ui.update(300,240);
    CHECK(g.read(child.ports)=="子" && g.read(primary.value)=="中文");
    CHECK(ui.editText({Compose,"next"}));
    ui.edit([&]{g.unmount(child.scope);});
    CHECK(ui.update(300,240).rows[0].focused && ui.focusedField()->editor->preedit.empty());
    CHECK(ui.editText({Insert,"!"}));
    ui.update(300,240);
    CHECK(g.read(primary.value)=="中文!");
    CHECK(ui.editText({Compose,"ime"}));
    ui.update(0,240);
    CHECK(!ui.focusedField() && ui.update(300,240).rows[0].editor->preedit.empty());
}

void privateMetadata() {
    Search s;
    s.ui.record();
    s.update();
    s.ui.route({Tab});
    CHECK(s.ui.editText({Compose,"private"}));
    CHECK(s.ui.editText({Insert,"private"}));
    s.update();
    CHECK(s.g.stopRecording().find("private")==std::string::npos);
    CHECK(s.ui.inspect().find("private")==std::string::npos);
}

int main() try {
    composition();
    editing();
    singleLine();
    measuredViewport();
    dragSelection();
    dragViewportAndCancellation();
    invalidAndLifecycle();
    privateMetadata();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
