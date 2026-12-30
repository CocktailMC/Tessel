#include <tessel/paint.hpp>
#include <tessel/counter_panel.hpp>
#include <iostream>
#include <thread>

using namespace tessel;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while(false)
template<class F> void reject(F action) {
    try { action(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("bad recording accepted");
}
struct Scene {
    Graph g;
    Column ui{g};
    Instance<CounterPanel::Ports> panel=ui.mount("a",CounterPanel{"<A&B>"});
    Button reset=ui.button("reset","RESET");
    Button other=ui.button("other","OTHER");
    std::size_t wire=g.wire(reset.activate,panel.ports.reset);
};
void interactive() {
    Scene a;
    a.ui.update(320,450);
    a.ui.record(true);
    a.ui.pushFocus(a.panel.scope);
    a.ui.route({InputKind::Enter});
    a.ui.popFocus();
    a.ui.update(320,450);
    CHECK(a.g.read(a.panel.ports.value)==1);
    auto before=a.ui.inspect(true);
    a.g.rewire(0,a.wire,"other.out",Policy::Deferred,true);
    CHECK(a.ui.inspect(true)==before);
    reject([&]{a.g.rewire(0,a.wire,"a/count.value",Policy::Batched);});
    CHECK(a.ui.inspect(true)==before);
    a.g.rewire(0,a.wire,"other.out",Policy::Deferred);
    a.ui.invoke("other");
    auto view=a.ui.update(380,500);
    CHECK(a.g.pending() && a.g.read(a.panel.ports.value)==1);
    auto output=svg(view);
    CHECK(output.find("&lt;A&amp;B&gt;")!=std::string::npos);
    CHECK(svg(view)==output && a.g.read(a.panel.ports.value)==1);
    a.ui.update(380,500);
    CHECK(a.g.read(a.panel.ports.value)==0);
    auto tape=a.g.stopRecording();
    Scene b;
    reject([&]{ b.ui.replay(tape.substr(0,tape.size()-4)); });
    auto damaged=tape;
    auto offset=damaged.rfind("bounds");
    CHECK(offset!=damaged.npos);
    damaged[offset]='x';
    reject([&]{ b.ui.replayBytes(damaged); });
    CHECK(b.g.frame()==0 && b.g.revision()==0 && b.ui.snapshot().rows.empty());
    b.ui.replay(tape);
    CHECK(b.ui.inspect(true)==a.ui.inspect(true));
    CHECK(svg(b.ui.snapshot())==svg(a.ui.snapshot()));
    CHECK(b.g.read(b.panel.ports.value)==0);
}
void inputs() {
    struct Model {
        Graph g;
        EventOut<int> source=g.events<int>("result");
        Fold<int,int> acc=g.fold<int>("acc",0,std::plus<int>{});
        ValueOut<std::string> text=g.source("text",std::string("initial"));
        int calls=0;
        Model() {
            g.wire(source,acc.in);
            auto effect=g.effect<int>("effects",[this](int){++calls;});
            g.wire(source,effect);
        }
    };
    Model a,b;
    a.g.record(true);
    a.g.set(a.text,"word\nsecond line");
    a.g.emit(a.source,2);
    a.g.tick();
    a.g.async(a.g.scope(),a.source,[](std::stop_token){return 40;});
    for (int i=0;i<1000 && !a.g.pending();++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    a.g.tick();
    CHECK(a.calls==2 && a.g.read(a.acc.value)==42);
    auto tape=a.g.stopRecording();
    CHECK(tape.starts_with("TESSEL/1 "));
    b.g.replay(tape);
    CHECK(b.calls==0 && b.g.read(b.acc.value)==42);
    CHECK(b.g.inspect(true)==a.g.inspect(true));
    Model c;
    c.g.record();
    c.g.set(c.text,"private");
    c.g.tick();
    auto metadata=c.g.stopRecording();
    CHECK(metadata.find("private")==std::string::npos);
    Model d;
    reject([&]{d.g.replay(metadata);});
    Graph wrong;
    reject([&]{wrong.replay(tape);});
}
void models() {
    ListModel all({{UINT32_MAX,"蓝🍵"},{7,""},{9,"B"}});
    auto record=[](const ListModel& model,bool payloads=true) {
        Graph g;
        g.source("rows",model);
        g.record(payloads);
        g.tick();
        return g.stopRecording();
    };
    auto tape=record(all);
    CHECK(tape.starts_with("TESSEL/2 "));
    CHECK(tape.ends_with(" 16:b2a87d3b749669df\ntick\nfinish\n"));
    CHECK(tape.find("蓝🍵")==std::string::npos);
    CHECK(record(all,false)=="TESSEL/METADATA/1\n1 tick\n1 finish\n");
    Graph g;
    auto data=g.source("rows",all);
    for (auto changed:{
        ListModel({{UINT32_MAX,"蓝🍵"},{7,""},{8,"B"}}),
        ListModel({{UINT32_MAX,"蓝🍵"},{7,""},{9,"A"}}),
        ListModel({{UINT32_MAX,"蓝🍵"},{9,"B"},{7,""}})
    }) {
        reject([&]{g.replay(record(changed));});
        CHECK(!g.frame() && g.read(data)==all);
    }
    auto at=tape.find(" 16:");
    CHECK(at!=std::string::npos);
    auto suffix=tape.substr(tape.find('\n'));
    reject([&]{g.replay(tape.substr(0,at)+" 0:"+suffix);});
    reject([&]{g.replay(tape.substr(0,at)+" 16:abc");});
    g.replay(tape);
    CHECK(g.frame()==1 && g.read(data)==all);

    Graph legacy;
    legacy.source("rows",all);
    auto v1=tape.substr(0,at)+suffix;
    v1[7]='1';
    legacy.replay(v1);
    CHECK(legacy.frame()==1);

    // Distinct slices can share the same underlying storage and size.
    auto first=all.matching("蓝"),last=all.matching("B");
    Graph a,b;
    a.source("left",first);
    a.source("right",last);
    b.source("left",first);
    b.source("right",first);
    a.record(true);
    auto slices=a.stopRecording();
    reject([&]{b.replay(slices);});
    Graph equivalent;
    equivalent.source("left",ListModel({{UINT32_MAX,"蓝🍵"}}));
    equivalent.source("right",ListModel({{9,"B"}}));
    equivalent.replay(slices);
}
void borrowedBytes() {
    struct State {
        Graph g;
        ValueOut<std::string> text=g.source("text",std::string{});
        ValueOut<ListModel> rows=g.source("rows",ListModel{});
    } source,copy;
    std::string value="line\none";
    value+='\0';
    value+="end";
    ListModel rows({{2,""},{7,"茶"},{42,"last"}});
    source.g.record(true);
    source.g.set(source.text,value);
    source.g.set(source.rows,rows);
    // Leave pending inputs in the graph past the lifetime of the tape.
    auto tape=source.g.stopRecording();
    auto pos=tape.rfind("42 4:last");
    CHECK(pos!=tape.npos);
    auto bad=tape;
    bad[pos+3]='8'; // must not read the next command as part of this label
    reject([&]{copy.g.replayBytes(bad);});
    reject([&]{copy.g.replayBytes(tape+"junk");});
    reject([&]{copy.g.replayBytes("TESSEL/1 16777216:short");});
    reject([&]{copy.g.replayBytes("TESSEL/1 16777217:");});
    CHECK(!copy.g.frame() && !copy.g.pending());
    {
        // A subrange, no NUL terminator, with classic whitespace around it.
        auto storage="junk\t\v"+tape+"\f\rjunk";
        copy.g.replayBytes(std::string_view(storage).substr(4,tape.size()+4));
        storage.assign(storage.size(),'x');
    }
    CHECK(copy.g.pending());
    copy.g.tick();
    CHECK(copy.g.read(copy.text)==value && copy.g.read(copy.rows)==rows);
}
constexpr std::size_t fieldLimit=16*1024*1024;
void overflow(Graph& g,std::string_view message="recording field too large") {
    CHECK(g.recording());
    try {
        (void)g.stopRecording();
        throw std::runtime_error("returned a partial recording");
    } catch (const std::invalid_argument& e) { CHECK(e.what()==message); }
    CHECK(!g.recording());
}
void oversizedInput() {
    Graph g;
    auto text=g.source("text",std::string{});
    g.record(true);
    g.set(text,std::string(fieldLimit+1,'x'));
    g.discardInputs();
    overflow(g);

    // Discard left this graph at frame zero. A new recording is independent
    // and an input exactly at the reader's limit must still round-trip.
    g.record(true);
    g.set(text,std::string(fieldLimit,'y'));
    g.discardInputs();
    auto tape=g.stopRecording();
    CHECK(tape.find(" 16777216:yyy")!=std::string::npos);
    Graph copy;
    copy.source("text",std::string{});
    copy.replay(tape);
    CHECK(!copy.pending());
}
void sessionLimit() {
    Graph g;
    auto text=g.source("text",std::string{});
    g.record(true);
    for (int i=0;i<4;++i) {
        g.set(text,std::string(fieldLimit,'x'));
        g.discardInputs();
    }
    g.set(text,"still running");
    g.tick();
    CHECK(g.read(text)=="still running");
    overflow(g,"recording too large");
}
void invalidPayload() {
    Graph g;
    auto number=g.source("number",0.0);
    g.record(true);
    reject([&]{g.set(number,std::numeric_limits<double>::infinity());});
    CHECK(!g.pending());
    g.set(number,42.0);
    g.tick();
    Graph copy;
    auto result=copy.source("number",0.0);
    copy.replay(g.stopRecording());
    CHECK(copy.read(result)==42.0);
}
void oversizedModel() {
    Graph g;
    auto data=g.source("rows",ListModel{});
    g.record(true);
    // Both labels fit independently. The serialized model includes keys
    // and lengths, so the enclosing field is over budget.
    std::vector<ListItem> items;
    for (unsigned i=1;i<=2;++i) items.push_back({i,std::string(fieldLimit/2,'x')});
    g.set(data,ListModel(std::move(items)));
    g.tick();
    CHECK(g.read(data).size()==2);
    overflow(g);
}
void oversizedText() {
    Graph g;
    Column ui(g);
    auto query=ui.textField("query","搜索");
    ui.record(true);
    ui.update(320,120);
    ui.route({InputKind::Tab});
    CHECK(ui.editText({EditKind::Compose,std::string(fieldLimit+1,'x')}));
    CHECK(ui.editText({EditKind::Insert,"茶"}));
    ui.update(320,120);
    CHECK(g.read(query.value)=="茶");
    overflow(g);
}
void oversizedStart() {
    Graph g;
    Column ui(g);
    ui.text("label",std::string(fieldLimit+1,'x'));
    ui.update(320,120);
    ui.record(true); // Already published view, sampled by Column::record itself.
    overflow(g);
    ui.record(false);
    CHECK(g.stopRecording()=="TESSEL/METADATA/1\n0 view\n0 finish\n");

    // A header failure precedes activation. Ordinary inspection is not
    // subject to the recording limit.
    Graph large;
    large.source("text",std::string(3*1024*1024,'<'));
    reject([&]{large.record(true);});
    CHECK(!large.recording() && large.inspect(true).size()>fieldLimit);
    large.record(false);
    CHECK(large.stopRecording()=="TESSEL/METADATA/1\n0 finish\n");
}
int main() try {
    interactive();
    inputs();
    models();
    borrowedBytes();
    oversizedInput();
    sessionLimit();
    invalidPayload();
    oversizedModel();
    oversizedText();
    oversizedStart();
}
catch (const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
