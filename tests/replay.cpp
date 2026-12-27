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
int main() try { interactive(); inputs(); }
catch (const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
