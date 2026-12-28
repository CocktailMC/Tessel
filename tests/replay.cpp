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
int main() try { interactive(); inputs(); models(); }
catch (const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
