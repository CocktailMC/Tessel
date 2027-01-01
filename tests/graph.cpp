#include <tessel/graph.hpp>
#include <algorithm>
#include <iostream>
#include <string_view>

using namespace tessel;
using enum Policy;

template<class A, class B>
concept Connects = requires(Graph& g, A a, B b) { g.wire(a,b); };
static_assert(Connects<ValueOut<int>, ValueIn<int>>);
static_assert(Connects<EventOut<int>, EventIn<int>>);
static_assert(!Connects<EventOut<int>, ValueIn<int>>);
static_assert(!Connects<ValueOut<int>, ValueIn<long>>);
static_assert(!Connects<ValueIn<int>, ValueOut<int>>);

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error("failed: " #expr); } while(false)
template<class Error = std::invalid_argument, class F>
void rejects(std::string_view reason, F f) {
    try { f(); }
    catch (const Error& e) {
        CHECK(std::string_view(e.what()).find(reason) != std::string_view::npos);
        return;
    }
    throw std::runtime_error("expected failure: " + std::string(reason));
}

void counter() {
    Graph g;
    auto button = g.events("plus");
    auto model = g.counter("count");
    auto text = g.map<std::int64_t,std::string>("total", [](auto n) { return std::to_string(n); });
    g.wire(button, model.inc);
    auto display = g.wire(model.value, text.in);
    g.validate();
    CHECK(g.read(text.out) == "0" && !g.pending());
    g.emit(button);
    g.emit(button);
    CHECK(g.read(model.value) == 0 && g.pending());
    g.tick();
    CHECK(g.read(text.out) == "2");
    CHECK(g.trace().size() == 3);
    CHECK(g.trace().back().wire == display && g.trace().back().frame == 1);
    CHECK(g.trace().back().to == "total.in");
    g.tick();
    CHECK(g.trace().empty() && g.read(model.value) == 2);
    rejects<std::logic_error>("sealed", [&] { g.events("late"); });
    rejects<std::logic_error>("sources", [&] { g.set(model.value, 17); });
}

void validation() {
    Graph g, foreign;
    auto src = g.source("src", 4);
    auto other = foreign.source("src", 1);
    auto wrong = g.source("double", 1.0);
    auto event = g.events<int>("event");
    auto dest = g.map<int,int>("dest", [](int v) { return v; });
    rejects("duplicate", [&] { g.source("src", 4); });
    rejects("foreign", [&] { g.wire(other, dest.in); });
    auto expired = [] { Graph temp; return temp.source("temp", 0); }();
    rejects("expired", [&] { g.wire(expired, dest.in); });
    rejects("Out -> In", [&] { g.wireDynamic(dest.in.erase(), src.erase()); });
    rejects("kind", [&] { g.wireDynamic(event.erase(), dest.in.erase()); });
    rejects("type", [&] { g.wireDynamic(wrong.erase(), dest.in.erase()); });
    rejects("policy", [&] { g.wire(src, dest.in, static_cast<Policy>(123)); });
    rejects("dest.in", [&] { g.validate(); });
    g.wire(src, dest.in);
    rejects("already", [&] { g.wire(src, dest.in); });
    g.validate();
    CHECK(g.read(dest.out) == 4);
}

void cycles() {
    auto identity = [](int x) { return x; };
    Graph g;
    auto a = g.map<int,int>("a", identity);
    auto b = g.map<int,int>("b", identity);
    g.wire(a.out, b.in, Deferred);
    g.wire(b.out, a.in);
    rejects("a.out -> b.in -> b.out -> a.in -> a.out", [&] { g.validate(); });
    Graph self;
    auto n = self.map<int,int>("n", identity);
    self.wire(n.out, n.in, Immediate);
    rejects("cycle", [&] { self.validate(); });
    Graph events;
    auto m = events.merge<int>("merge");
    events.wire(events.events<int>("start"), m.left);
    events.wire(m.out, m.right);
    rejects("cycle", [&] { events.validate(); });
}

void valuePolicies() {
    Graph g;
    auto x = g.source("x", 5);
    std::vector<int> immediate, batched, deferred;
    auto a = g.map<int,int>("a", [&](int v) { immediate.push_back(v); return v; });
    auto b = g.map<int,int>("b", [&](int v) { batched.push_back(v); return v; });
    auto c = g.map<int,int>("c", [&](int v) { deferred.push_back(v); return v; });
    g.wire(x, a.in, Immediate);
    g.wire(x, b.in);
    g.wire(x, c.in, Deferred);
    g.validate();
    CHECK(g.read(c.out) == 5);
    g.set(x, 6);
    g.set(x, 6);
    g.set(x, 7);
    g.tick();
    CHECK((immediate == std::vector<int>{5,6,7}));
    CHECK((batched == std::vector<int>{5,7}));
    CHECK((deferred == std::vector<int>{5}));
    CHECK(g.pending());
    g.tick();
    CHECK((deferred == std::vector<int>{5,7}));
    CHECK(!g.pending());
    g.set(x, 8);
    g.set(x, 7);
    g.tick();
    CHECK(batched.size() == 2 && !g.pending());
}

void diamond() {
    Graph g;
    std::vector<int> seen;
    auto sum = g.combine<int,int,int>("sum", [&](int a, int b) { seen.push_back(a+b); return a+b; });
    auto twice = g.map<int,int>("twice", [](int x) { return 2*x; });
    auto square = g.map<int,int>("square", [](int x) { return x*x; });
    auto x = g.source("x", 1);
    g.wire(twice.out, sum.left);
    g.wire(square.out, sum.right);
    g.wire(x, twice.in);
    g.wire(x, square.in);
    g.set(x, 2);
    g.tick();
    CHECK((seen == std::vector<int>{3,8}));
    g.set(x, -2);
    g.tick();
    CHECK(g.read(sum.out) == 0 && g.trace().size() == 3);
}

void deferredJoin() {
    Graph g;
    auto x = g.source("x", 0);
    auto y = g.source("y", 0);
    std::vector<int> seen;
    auto pair = g.combine<int,int,int>("pair", [&](int a, int b) {
        seen.push_back(10*a+b);
        return 10*a+b;
    });
    g.wire(x, pair.left, Deferred);
    g.wire(y, pair.right, Deferred);
    g.set(x, 1);
    g.set(y, 2);
    g.tick();
    CHECK(g.read(pair.out) == 0);
    g.set(x, 3);
    g.tick();
    CHECK(g.read(pair.out) == 12);
    g.tick();
    CHECK((seen == std::vector<int>{0,12,32}));
}

void eventPolicies() {
    Graph g;
    auto slow = g.events<char>("slow");
    auto fast = g.events<char>("fast");
    auto late = g.events<char>("late");
    auto m = g.merge<char>("first");
    auto all = g.merge<char>("all");
    auto result = g.fold<char>("log", std::string{}, [](auto s, char c) { return s+c; });
    g.wire(slow, m.left);
    g.wire(fast, m.right, Immediate);
    g.wire(m.out, all.left, Immediate);
    g.wire(late, all.right, Deferred);
    g.wire(all.out, result.in, Immediate);
    g.emit(slow, 'a');
    g.emit(fast, 'b');
    g.emit(late, 'c');
    g.emit(late, 'c');
    g.tick();
    CHECK(g.read(result.value) == "ba");
    g.emit(fast, 'd');
    g.tick();
    CHECK(g.read(result.value) == "baccd");
    CHECK(!g.pending());
}

void feedback() {
    Graph g;
    auto prev = g.delay("prev", 0);
    auto next = g.map<int,int>("next", [](int n) { return std::min(3,n+1); });
    g.wire(prev.out, next.in);
    g.wire(next.out, prev.in);
    g.validate();
    CHECK(g.read(prev.out) == 0);
    for (int i=1; i<=3; ++i) {
        CHECK(g.pending());
        g.tick();
        CHECK(g.read(prev.out) == i);
    }
    CHECK(!g.pending());

    Graph e;
    auto source = e.events<int>("source");
    auto delayed = e.delayEvent<int>("delay");
    auto digits = e.fold<int>("digits", 0, [](int n, int d) { return n*10+d; });
    e.wire(source, delayed.in);
    e.wire(delayed.out, digits.in);
    e.emit(source, 1);
    e.emit(source, 2);
    e.tick();
    CHECK(e.read(digits.value) == 0 && e.pending());
    e.tick();
    CHECK(e.read(digits.value) == 12 && !e.pending());
}

void changes() {
    Graph g;
    auto x = g.source("x", 1);
    auto changed = g.changes<int>("changes");
    auto sum = g.fold<int>("sum", 0, std::plus<int>{});
    g.wire(x, changed.in, Immediate);
    g.wire(changed.out, sum.in);
    g.validate();
    CHECK(!g.pending());
    g.set(x, 2);
    g.set(x, 1);
    g.tick();
    CHECK(!g.pending());
    g.set(x, 2);
    g.set(x, 3);
    g.tick();
    CHECK(g.read(sum.value) == 0);
    g.tick();
    CHECK(g.read(sum.value) == 3);
}

void resetFold() {
    Graph g;
    auto source=g.source("source",std::string{"ab"});
    auto backup=g.source("backup",std::string{"backup"});
    auto events=g.events<int>("events");
    auto fold=g.resetFold<std::string,int,int>("fold",[](const auto& s) {
        if (s.empty()) throw std::invalid_argument("empty reset");
        return int(s.size());
    },[](int n,int delta){return n+delta;});
    auto view=g.map<int,int>("view",[](int n){return n*2;});
    auto wire=g.wire(source,fold.reset);
    g.wire(events,fold.in);
    g.wire(fold.value,view.in);
    g.validate();
    CHECK(g.read(view.out)==4);
    g.emit(events,3);
    g.emit(events,1);
    g.set(source,"ab");
    g.tick();
    CHECK(g.read(view.out)==12);
    g.emit(events,7);
    g.set(source,"cd"); // Same length, different reset value, delivered after batched events.
    g.tick();
    CHECK(g.read(view.out)==4 && !g.pending());
    g.set(source,"");
    g.emit(events,5);
    rejects("empty reset",[&]{g.tick();});
    CHECK(g.read(fold.value)==2 && g.pending());
    g.discardInputs();
    g.edit([&]{g.disconnect(wire); wire=g.wire(backup,fold.reset,Immediate);});
    CHECK(g.read(view.out)==12);
    g.set(backup,"x");
    g.emit(events,8);
    g.tick();
    CHECK(g.read(view.out)==18);
    g.edit([&]{g.disconnect(wire); g.wire(source,fold.reset,Deferred);});
    CHECK(g.read(fold.value)==2);
    g.set(source,"new");
    g.tick();
    CHECK(g.pending() && g.read(fold.value)==2);
    g.emit(events,4);
    g.tick();
    CHECK(g.read(view.out)==14 && !g.pending());

    Graph loop;
    auto e=loop.events<int>("events");
    auto cyclic=loop.resetFold<int,int,int>("cyclic",[](int n){return n;},[](int n,int){return n;});
    loop.wire(cyclic.value,cyclic.reset,Deferred);
    loop.wire(e,cyclic.in);
    rejects("cycle",[&]{loop.validate();});
}

void filterMapWith() {
    for (auto policy:{Immediate,Batched,Deferred}) {
        Graph g;
        auto context=g.source("limit",2);
        auto event=g.events<int>("input");
        auto gate=g.filterMapWith<int,int,std::string>("gate",[](int limit,int n)->std::optional<std::string>{
            if (n<0) throw std::invalid_argument("negative event");
            if (n>limit) return {};
            return std::to_string(n);
        });
        auto log=g.fold<std::string>("log",std::string{},std::plus<std::string>{});
        g.wire(context,gate.left,policy);
        g.wire(event,gate.right,Batched);
        g.wire(gate.out,log.in);
        g.validate();
        CHECK(g.inspect().find("filterMapWith")!=std::string::npos && !g.pending());
        g.emit(event,3);
        g.emit(event,2);
        g.emit(event,2);
        g.set(context,3);
        g.tick();
        auto first=std::string(policy==Immediate?"322":"22");
        CHECK(g.read(log.value)==first && g.pending()==(policy==Deferred));
        g.emit(event,3);
        g.tick();
        CHECK(g.read(log.value)==first+"3" && !g.pending());
        g.set(context,9);
        g.tick();
        if (policy==Deferred) g.tick();
        CHECK(g.read(log.value)==first+"3" && !g.pending());
        g.set(context,0);
        g.emit(event,1);
        g.emit(event,-1);
        rejects("negative event",[&]{g.tick();});
        CHECK(g.read(context)==9 && g.read(log.value)==first+"3");
        g.discardInputs();
        CHECK(!g.pending());
    }
    Graph loop;
    auto trigger=loop.events<int>("trigger");
    auto fold=loop.fold<int>("sum",0,std::plus<int>{});
    auto gate=loop.filterMapWith<int,int,int>("gate",std::plus<int>{});
    loop.wire(fold.value,gate.left);
    loop.wire(trigger,gate.right);
    loop.wire(gate.out,fold.in);
    rejects("cycle",[&]{loop.validate();});
}

void rollback() {
    Graph g;
    auto e = g.events("source");
    auto initial = std::numeric_limits<std::int64_t>::max()-1;
    auto c = g.counter("counter", initial);
    g.wire(e, c.inc);
    g.emit(e);
    g.emit(e);
    rejects<std::overflow_error>("overflow", [&] { g.tick(); });
    CHECK(g.frame() == 0 && g.read(c.value) == initial && g.pending());
    g.discardInputs();
    g.emit(e);
    g.tick();
    CHECK(g.read(c.value) == initial+1 && !g.pending());
}
int main() try {
    counter();
    validation();
    cycles();
    valuePolicies();
    diamond();
    deferredJoin();
    eventPolicies();
    feedback();
    changes();
    resetFold();
    filterMapWith();
    rollback();
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
