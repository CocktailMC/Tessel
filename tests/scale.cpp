#include <tessel/counter_panel.hpp>
#include <tessel/paint.hpp>
#include <chrono>
#include <cmath>
#include <iostream>

using namespace tessel;
using enum InputKind;
using Index = std::int64_t;
using Clock = std::chrono::steady_clock;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)
template<class F> void reject(F f) {
    try { f(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("invalid operation accepted");
}
auto elapsed(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-start).count();
}

void plan() {
    Graph g;
    auto a = g.source("a",1), b = g.source("b",20);
    auto twice = [](int n){ return 2*n; };
    auto x = g.map<int,int>("x",twice);
    auto y = g.map<int,int>("y",twice);
    auto join = g.combine<int,int,int>("join",std::plus<int>{});
    auto wire = g.wire(a,x.in);
    auto second = g.wire(a,y.in);
    g.wire(x.out,join.left);
    g.wire(y.out,join.right);
    int unrelated = 0;
    for (int i=0;i<1000;++i) {
        auto src = g.source("input"+std::to_string(i),i);
        auto out = g.map<int,int>("out"+std::to_string(i),[&](int n){ ++unrelated; return n; });
        g.wire(src,out.in);
    }
    g.validate();
    CHECK(g.stats().planBuilds==1 && unrelated==1000);
    g.edit([&] {
        g.disconnect(wire);
        g.disconnect(second);
        wire = g.wire(b,x.in);
        second = g.wire(b,y.in);
    });
    auto s = g.stats();
    CHECK(s.planBuilds==1 && s.planVisits==4 && s.computations==3);
    CHECK(g.read(join.out)==80 && unrelated==1000);
    g.set(b,21);
    g.tick();
    CHECK(g.read(join.out)==84 && unrelated==1000 && g.stats().computations==3);
    reject([&]{g.edit([&]{g.disconnect(wire);});});
    reject([&]{g.edit([&]{g.disconnect(wire);g.wire(join.out,x.in);});});
    CHECK(g.read(join.out)==84 && g.revision()==1);
    // A valid edge in the opposite rank direction must recompute the order.
    g.edit([&]{g.disconnect(wire); wire=g.wire(y.out,x.in);});
    CHECK(g.stats().planBuilds==2 && g.read(join.out)==126 && unrelated==1000);
    g.edit([&]{g.disconnect(second); second=g.wire(a,y.in,Policy::Deferred);});
    CHECK(g.read(join.out)==6);
    g.set(a,7);
    g.tick();
    CHECK(g.pending() && g.read(join.out)==6);
    g.edit([&]{g.disconnect(wire); g.wire(b,x.in);});
    CHECK(g.pending() && g.read(join.out)==44);
    g.tick();
    CHECK(g.read(join.out)==56 && unrelated==1000);
}

struct ListScene {
    Graph g;
    Column ui{g,{0,0}};
    int labels = 0;
    ListPorts list = ui.virtualList("rows",1'000'000,[this](Index i){
        ++labels;
        return "Row "+std::to_string(i);
    },{24});
    Fold<Index,Index> position = g.fold<Index>("position",Index{0},std::plus<Index>{});
    Fold<Index,Index> selected = g.fold<Index>("selected",Index{-1},[](Index,Index i){ return i; });
    ListScene() {
        g.wire(list.scroll,position.in);
        g.wire(position.value,list.first);
        g.wire(list.activate,selected.in);
    }
    const Snapshot& update() { return ui.update(800,480); }
    void scroll(int lines) { ui.route({Scroll,10,10,false,false,lines}); }
};

void virtualRows() {
    auto start = Clock::now();
    ListScene scene;
    auto& ui = scene.ui;
    auto first = scene.update();
    CHECK(first.rows.size()==20 && scene.labels==20 && scene.g.stats().nodes==5);
    CHECK(first.rows.front().key=="rows/0" && first.rows.back().text=="Row 19");
    auto id = first.rows[1].id;
    CHECK(ui.focus(id));
    scene.scroll(1);
    auto& scrolled = scene.update();
    CHECK(scrolled.rows[0].id==id && scrolled.rows[0].focused);
    CHECK(ui.stats().generated==1 && ui.stats().layoutPasses==1);
    CHECK(!ui.invoke(first.rows[0].id));
    ui.route({Space});
    scene.update();
    CHECK(scene.g.read(scene.selected.value)==1);
    ui.route({Down,12,12});
    CHECK(ui.captured());
    scene.scroll(900000);
    scene.update();
    CHECK(!ui.captured() && !ui.invoke(id));
    ui.route({Up,12,12});
    ui.route({Enter});
    scene.update();
    CHECK(scene.g.read(scene.selected.value)==1);
    CHECK(ui.invoke("rows/900002"));
    scene.update();
    CHECK(scene.g.read(scene.selected.value)==900002);
    scene.scroll(999999);
    CHECK(scene.update().rows.size()==1 && ui.snapshot().rows[0].key=="rows/999999");
    scene.scroll(-2000000);
    CHECK(scene.update().rows.front().id==first.rows.front().id);
    CHECK(ui.update(0,480).rows.empty());
    CHECK(ui.update(800,25).rows.back().bounds.h==1);
    CHECK(first.rows[1].text=="Row 1" && first.rows[1].id==id);
    CHECK(scene.g.stats().nodes==5 && scene.g.stats().queued==0);
    std::cout << "1M virtual items: 20 visible, " << scene.labels << " labels across test, "
              << elapsed(start) << " us\n";

    ListScene source, replay;
    source.update();
    source.ui.record(true);
    source.scroll(789123);
    source.update();
    CHECK(source.ui.invoke("rows/789130"));
    source.update();
    replay.ui.replay(source.g.stopRecording());
    CHECK(replay.g.read(replay.selected.value)==789130);
    CHECK(svg(replay.ui.snapshot())==svg(source.ui.snapshot()));
}

void layoutAndDrawing() {
    Graph g;
    Column ui(g,{0,0});
    auto source = g.source<Index>("source",5);
    auto n = ui.number("total","Total",{32});
    g.wire(source,n.value);
    auto b = ui.button("go","Go",{32});
    auto counter = g.counter("count");
    g.wire(b.activate,counter.inc);
    int layouts = 0, paints = 0;
    ui.setLayout([&](int w,int,std::span<ct_rect> boxes){
        ++layouts;
        CHECK(boxes.size()==2);
        boxes[0].w = w/2.f;
        boxes[1] = {w/2.f,0,w/2.f,32};
        if (w==1) boxes[1].x = std::numeric_limits<float>::quiet_NaN();
    });
    ui.setPaint("total",[&](Painter& p,const RowSnapshot& row){
        ++paints;
        p.rounded(row.bounds,0xaabbcc,3);
        p.text(row.bounds,"<"+row.text+">",16,0,true);
    });
    auto first = ui.update(200,100);
    auto output = svg(first);
    CHECK(output.find("&lt;5&gt;")!=std::string::npos && output.find("#aabbcc")!=std::string::npos);
    CHECK(svg(first)==output && layouts==1 && paints==1);
    ui.route({Down,140,15});
    ui.route({Up,140,15});
    ui.update(200,100);
    CHECK(g.read(counter.value)==1 && paints==1 && layouts==1);
    CHECK(ui.stats().painted==1 && ui.stats().reused==1);
    g.set(source,Index{9});
    ui.update(200,100);
    CHECK(paints==2 && layouts==1 && ui.stats().painted==1 && ui.stats().reused==1);
    CHECK(svg(ui.snapshot()).find("&lt;9&gt;")!=std::string::npos && svg(first)==output);
    reject([&]{ ui.update(1,100); });
    CHECK(ui.snapshot().width==200 && ui.snapshot().rows[1].bounds.x==100);
    CHECK(ui.update(240,100).rows[1].bounds.x==120 && paints==3);
}

void manyPanels() {
    Graph g;
    Column ui(g,{0,0});
    auto reset = g.events("reset");
    constexpr int count = 64;
    auto start = Clock::now();
    for (int i=0;i<count;++i) {
        auto key = "counter"+std::to_string(i);
        auto panel = ui.mount(key,CounterPanel{key});
        g.wire(reset,panel.ports.reset);
    }
    ui.update(320,134*count);
    auto build = elapsed(start);
    start = Clock::now();
    for (int i=0;i<100;++i) {
        CHECK(ui.invoke("counter32/plus"));
        ui.update(320,134*count);
        CHECK(ui.stats().painted==1 && ui.stats().reused==3*count-1);
        CHECK(ui.stats().layoutPasses==1 && g.stats().computations==1);
    }
    CHECK(ui.snapshot().rows[32*3+1].text=="100");
    CHECK(ui.snapshot().rows[33*3+1].text=="0");
    std::cout << count << " panels: build " << build << " us, 100 updates "
              << elapsed(start) << " us, 1/192 drawings rebuilt per update\n";
    g.emit(reset);
    CHECK(ui.update(320,134*count).rows[32*3+1].text=="0");
}

void listEdges() {
    Graph g;
    Column ui(g,{0,2});
    auto label = [](Index n){ return std::to_string(n); };
    reject([&]{ ui.virtualList("invalid",-1,label); });
    reject([&]{ ui.virtualList("invalid",2,label,{0}); });
    auto pos = g.source<Index>("pos",0);
    auto empty = ui.virtualList("empty",0,label);
    auto list = ui.virtualList("list",99,label,{20},2);
    auto tail = ui.button("tail","Tail");
    auto count = g.counter("count");
    g.wire(pos,empty.first);
    g.wire(pos,list.first);
    g.wire(tail.activate,count.inc);
    reject([&]{ ui.text("list/4","ambiguous"); });
    reject([&]{ ui.text("tail","duplicate"); });
    CHECK(ui.update(150,100).rows.size()==3);
    CHECK(ui.snapshot().rows.back().bounds.y==46);
    CHECK(ui.focus(ui.snapshot().rows.back().id));
    g.set(pos,98);
    auto& last=ui.update(150,100);
    CHECK(last.rows.size()==2 && last.rows.back().focused);
    ui.route({Enter});
    ui.update(150,100);
    CHECK(g.read(count.value)==1);
}

void pureExtensions() {
    Graph g;
    Column ui(g);
    auto input = g.events("input");
    auto counter = g.counter("count");
    g.wire(input,counter.inc);
    ui.text("label","Label");
    ui.setPaint("label",[&](Painter&,const RowSnapshot&){g.emit(input);});
    bool rejected = false;
    try { ui.update(100,100); }
    catch (const std::logic_error&) { rejected = true; }
    CHECK(rejected && !g.pending() && ui.snapshot().rows.empty());
    ui.setPaint("label",{});
    CHECK(ui.update(100,100).rows.size()==1 && g.read(counter.value)==0);
}

void scopeStress() {
    Graph g;
    Column ui(g,{0,0});
    auto reset = g.events("reset");
    ui.update(320,300);
    auto baseline = g.stats();
    auto start = Clock::now();
    for (int i=0;i<200;++i) {
        std::optional<Scope> scope;
        ui.edit([&]{
            auto mod = ui.mount("module",[&](Graph& child,Column& column){
                auto panel = CounterPanel{"Counter",i}(child,column);
                auto list = column.virtualList("more",100000,[](Index n){return std::to_string(n);});
                child.wire(panel.value,list.first);
                return panel;
            });
            scope=mod.scope;
            g.wire(reset,mod.ports.reset);
        });
        auto& snapshot = ui.update(320,300);
        CHECK(snapshot.rows[3].key=="module/more/"+std::to_string(i));
        ui.pushFocus(*scope);
        ui.route({Down,60,150});
        CHECK(ui.captured());
        auto id = snapshot.rows[3].id;
        ui.edit([&]{ g.unmount(*scope); });
        CHECK(!ui.captured() && !ui.invoke(id) && ui.update(320,300).rows.empty());
        auto s = g.stats();
        CHECK(s.nodes==baseline.nodes && s.slots==baseline.slots && s.wires==baseline.wires);
        CHECK(s.scopes==0 && s.queued==0 && g.inspect().find("\"wires\":[]")!=std::string::npos);
    }
    std::cout << "200 mount/unmount cycles: " << elapsed(start) << " us\n";
}
int main() try {
    plan();
    virtualRows();
    listEdges();
    pureExtensions();
    layoutAndDrawing();
    manyPanels();
    scopeStress();
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
