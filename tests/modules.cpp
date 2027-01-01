#include "../examples/counter_panel.hpp"
#include <iostream>
#include <future>
#include <thread>
using namespace tessel;
using namespace std::chrono_literals;
#define CHECK(x) do { if (!(x)) throw std::runtime_error("failed: " #x); } while (false)
template<class F> void fails(F f) {
    try { f(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("expected invalid_argument");
}
void panels() {
    Graph g;
    Column ui(g,{10,5});
    auto a = ui.mount("left", CounterPanel{"A"});
    auto b = ui.mount("right", CounterPanel{"B",10});
    auto reset = ui.button("reset","All");
    auto w = g.wire(reset.activate,a.ports.reset);
    g.wire(reset.activate,b.ports.reset);
    ui.update(300,500);
    auto update = [&] { ui.update(300,500); };
    auto check = [&](int x,int y) {
        update();
        CHECK(g.read(a.ports.value) == x && g.read(b.ports.value) == y);
    };
    CHECK(ui.invoke("left/plus") && ui.invoke("right/plus") && ui.invoke("left/plus"));
    check(2,11);
    CHECK(ui.invoke("reset"));
    check(0,10);
    ui.route({InputKind::Tab});
    ui.pushFocus(b.scope);
    ui.route({InputKind::Tab});
    ui.route({InputKind::Enter});
    CHECK(!ui.invoke("left/plus") && !ui.invoke("reset"));
    check(0,11);
    ui.popFocus();
    ui.route({InputKind::Enter});
    check(1,11);
    auto oldId = ui.snapshot().rows[2].id;
    fails([&]{ ui.edit([&] { g.disconnect(w); }); });
    CHECK(g.alive(a.scope) && ui.invoke("reset"));
    check(0,10);
    auto r = ui.snapshot().rows[2].bounds;
    ui.route({InputKind::Down,r.x+20,r.y+15});
    CHECK(ui.captured());
    ui.edit([&]{ g.unmount(a.scope); });
    CHECK(!ui.captured() && !g.alive(a.scope));
    ui.route({InputKind::Up,r.x+20,r.y+15});
    update();
    CHECK(ui.snapshot().rows.size()==4 && ui.snapshot().rows[2].focused);
    CHECK(!ui.invoke(oldId));
    fails([&]{ g.read(a.ports.value); });
    auto old = a;
    CHECK(ui.invoke("reset"));
    ui.edit([&]{
        a = ui.mount("left",CounterPanel{"A",4});
        g.wire(reset.activate,a.ports.reset);
    });
    check(4,10);
    CHECK(!ui.invoke(oldId) && !g.alive(old.scope));
    ui.pushFocus(a.scope);
    update();
    CHECK(ui.invoke("left/plus"));
    check(5,10);
    ui.edit([&]{ g.unmount(a.scope); });
    update();
    CHECK(ui.snapshot().rows[2].focused && ui.invoke("reset"));
    CHECK(g.read(b.ports.value)==10);
}
void transactions() {
    Graph g;
    auto x = g.source("x",1), y = g.source("y",9);
    auto n = g.map<int,int>("out",[](int i){return i+1;});
    auto wire = g.wire(x,n.in);
    auto source = g.events("source"), other = g.events("other");
    auto count = g.counter("count");
    auto old = g.wire(source,count.inc,Policy::Deferred);
    g.emit(source);
    g.tick();
    CHECK(g.pending());
    fails([&]{ g.edit([&]{ g.disconnect(wire); g.wire(n.out,n.in); }); });
    CHECK(g.read(n.out)==2 && g.pending() && g.revision()==0);
    g.emit(other);
    g.edit([&]{
        g.disconnect(wire);
        g.wire(y,n.in);
        g.disconnect(old);
        g.wire(other,count.inc);
    });
    CHECK(g.read(n.out)==10 && g.revision()==1);
    g.tick();
    CHECK(g.read(count.value)==0);
    g.emit(other);
    g.tick();
    CHECK(g.read(count.value)==1);
    fails([&]{g.edit([&]{ g.disconnect(old); });});
    std::optional<ValueOut<int>> stale;
    fails([&]{g.edit([&]{
        stale = g.source("temporary",3);
        g.map<int,int>("unbound",[](auto i){ return i; });
    });});
    g.edit([&]{ g.source("temporary",4); });
    fails([&]{ g.read(*stale); });
}
void scoped() {
    Graph g;
    std::optional<ValueOut<int>> leak;
    std::optional<Scope> inner;
    auto module = g.mount("outer",[&](Graph& b){
        leak = b.source("private",42);
        auto nested = b.mount("inner",[](Graph& h){return h.expose(h.source("x",4));});
        inner = nested.scope;
        return b.expose(nested.ports);
    });
    auto n = g.map<int,int>("result",[](int i){return i;});
    fails([&]{g.wire(*leak,n.in);});
    auto wire = g.wire(module.ports,n.in);
    auto fallback = g.source("fallback",10);
    g.validate();
    CHECK(g.read(n.out)==4);
    fails([&]{g.read(*leak);});
    fails([&]{g.edit([&]{ g.unmount(module.scope); });});
    CHECK(g.alive(*inner));
    g.edit([&]{ g.disconnect(wire); g.unmount(module.scope); g.wire(fallback,n.in); });
    CHECK(!g.alive(*inner) && g.read(n.out)==10);
}
void liveEdit() {
    Graph g;
    Column ui(g);
    auto x = g.source<std::int64_t>("x",1), y = g.source<std::int64_t>("y",2);
    auto label = ui.number("value");
    auto change = ui.button("change","Change");
    auto w = g.wire(x,label.value);
    auto edit = g.effect<Unit>("swap",[&](Unit){
        ui.edit([&]{ g.disconnect(w); g.wire(y,label.value); });
    });
    g.wire(change.activate, edit);
    CHECK(ui.update(300,200).rows[0].text == "1");
    CHECK(ui.invoke("change"));
    CHECK(ui.update(300,200).rows[0].text == "2");
    fails([&]{
        ui.edit([&]{ ui.mount("broken",CounterPanel{"Missing reset"}); });
    });
    CHECK(ui.update(300,200).rows.size()==2);
}
void reuse() {
    Graph g;
    Column ui(g);
    auto reset = g.events("reset");
    ui.update(320,320);
    for (int i=0; i<50; ++i) {
        std::optional<Instance<CounterPanel::Ports>> mounted;
        ui.edit([&]{
            mounted = ui.mount("panel",CounterPanel{"Panel",i});
            g.wire(reset,mounted->ports.reset);
        });
        auto id = ui.update(320,320).rows.at(2).id;
        CHECK(ui.invoke(id));
        ui.update(320,320);
        CHECK(g.read(mounted->ports.value)==i+1);
        ui.edit([&]{ g.unmount(mounted->scope); });
        CHECK(ui.update(320,320).rows.empty() && !ui.invoke(id));
    }
}
void tasks() {
    Graph g;
    auto mod = g.mount("owner",[](Graph& h){return h.expose(h.source("x",0));});
    auto input = g.events<int>("input");
    auto sum = g.fold<int>("sum",0,std::plus<int>{});
    g.wire(input,sum.in);
    auto failed=g.events("failed");
    auto errors=g.counter("errors");
    g.wire(failed,errors.inc);
    Graph foreign;
    auto other=foreign.events("foreign");
    fails([&]{ g.async(g.scope(),input,other,[](std::stop_token){return 42;}); });
    std::promise<void> stopped;
    auto observed = stopped.get_future();
    g.async(mod.scope,input,[&](std::stop_token stop) {
        while (!stop.stop_requested()) std::this_thread::sleep_for(1ms);
        stopped.set_value();
        return 99;
    });
    fails([&]{g.edit([&]{g.unmount(mod.scope); g.map<int,int>("broken",[](int i){return i;});});});
    CHECK(observed.wait_for(5ms)==std::future_status::timeout);
    g.edit([&]{g.unmount(mod.scope);});
    CHECK(observed.wait_for(2s)==std::future_status::ready);
    auto cancel = g.async(g.scope(),input,[](std::stop_token){ return 500; });
    cancel.request_stop();
    g.async(g.scope(),input,failed,[](std::stop_token)->int {throw std::runtime_error("expected failure");});
    g.async(g.scope(),input,[](std::stop_token){ return 7; });
    for (int i=0; g.runningTasks() && i<2000; ++i) {
        if (g.pending()) g.tick();
        std::this_thread::sleep_for(1ms);
    }
    CHECK(!g.runningTasks() && g.read(sum.value)==7 && g.read(errors.value)==1);
}
int main() try {
    panels(); transactions(); scoped(); liveEdit(); reuse(); tasks();
} catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
