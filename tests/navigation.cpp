#include <tessel/paint.hpp>
#include <algorithm>
#include <iostream>

using namespace tessel;
using enum InputKind;
using Index=std::int64_t;
using Log=std::vector<Index>;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__)+": "+#x); } while (false)

namespace {
std::string focused(const Snapshot& view) {
    std::string result;
    for (auto& row:view.rows) if (row.focused) {
        CHECK(result.empty() && row.canFocus());
        result=row.key;
    }
    return result;
}

struct Scene {
    Graph g;
    Column ui{g,{0,0}};
    Fold<Index,Index> offset;
    Fold<Index,Log> actions;
    int generated=0;
    explicit Scene(Index n=1'000'000,Policy scroll=Policy::Batched,Policy first=Policy::Batched)
        : offset(g.fold<Index>("offset",Index{0},[n](Index old,Index delta){
              return old+std::clamp(delta,-old,std::max<Index>(0,n-1)-old);
          })),
          actions(g.fold<Index>("actions",Log{},[](Log a,Index key){a.push_back(key);return a;})) {
        auto items=ui.virtualList("items",n,[this](Index i){++generated; return std::to_string(i);},{20});
        g.wire(items.scroll,offset.in,scroll);
        g.wire(offset.value,items.first,first);
        g.wire(items.activate,actions.in);
    }
    const Snapshot& frame(int height=60) { return ui.update(180,height); }
    void expect(Index first,Index item) {
        auto& view=frame();
        CHECK(view.rows.at(0).key=="items/"+std::to_string(first));
        CHECK(focused(view)=="items/"+std::to_string(item));
        CHECK(g.read(offset.value)==first);
    }
};

void batches() {
    Scene scene;
    auto& ui=scene.ui;
    ui.record(true);
    scene.frame();
    ui.route({Tab});
    scene.expect(0,0);
    ui.route({ArrowDown});
    ui.route({Enter});
    scene.expect(0,1);
    CHECK(scene.g.read(scene.actions.value)==Log{1});
    for (int i=0;i<5;++i) ui.route({ArrowDown,0,0,false,true});
    ui.route({Enter});
    ui.route({Enter,0,0,false,true});
    scene.expect(4,6);
    CHECK(ui.pending() && scene.g.read(scene.actions.value)==Log{1});
    scene.expect(4,6);
    CHECK((scene.g.read(scene.actions.value)==Log{1,6}));
    ui.route({ListEnd});
    ui.route({Space});
    ui.route({ArrowUp});
    ui.route({Enter});
    scene.expect(999997,999998);
    CHECK(ui.snapshot().rows.back().position->count==1'000'000);
    CHECK(ui.snapshot().rows.back().position->index==999999);
    scene.expect(999997,999998);
    CHECK((scene.g.read(scene.actions.value)==Log{1,6,999999,999998}));
    ui.route({PageUp});
    scene.expect(999994,999995);
    ui.route({PageDown});
    scene.expect(999997,999998);
    ui.route({ListHome});
    scene.expect(0,0);
    ui.route({ArrowUp});
    scene.expect(0,0);
    CHECK(!ui.pending() && scene.generated<=18);
    Scene replay;
    replay.ui.replay(scene.g.stopRecording());
    CHECK(replay.ui.inspect(true)==ui.inspect(true));
    CHECK(svg(replay.ui.snapshot())==svg(ui.snapshot()));
    CHECK(replay.g.read(replay.actions.value)==scene.g.read(scene.actions.value));
}

void edges() {
    Scene large(INT64_MAX);
    large.frame();
    large.ui.route({Tab});
    large.ui.route({ListEnd});
    large.ui.route({PageDown});
    large.ui.route({ArrowDown});
    large.expect(INT64_MAX-3,INT64_MAX-1);
    large.ui.route({ListHome});
    large.expect(0,0);
    Scene empty(0);
    empty.frame();
    for (auto key:{Tab,ArrowDown,PageUp,ListEnd,Enter}) empty.ui.route({key});
    CHECK(empty.frame().rows.empty() && !empty.ui.pending());

    // The clipped third row is pointer-accessible, but a keyboard page is two full rows.
    Scene clipped(20);
    clipped.frame(45);
    clipped.ui.route({Tab});
    clipped.ui.route({PageDown});
    auto& view=clipped.frame(45);
    CHECK(view.rows[0].key=="items/2" && view.rows[0].focused && view.rows.size()==3);
    clipped.frame(5);
    clipped.ui.route({PageDown});
    CHECK(focused(clipped.frame(5))=="items/3");
}

void deferred() {
    for (auto event:{Policy::Immediate,Policy::Batched,Policy::Deferred}) {
        for (auto value:{Policy::Immediate,Policy::Batched,Policy::Deferred}) {
            Scene scene(20,event,value);
            scene.ui.record(true);
            scene.frame();
            scene.ui.route({Tab});
            scene.ui.route({ListEnd});
            scene.ui.route({Space});
            int waits=(event==Policy::Deferred)+(value==Policy::Deferred);
            for (int i=0;i<waits;++i) CHECK(focused(scene.frame())=="items/0" && scene.ui.pending());
            scene.expect(17,19);
            CHECK(scene.g.read(scene.actions.value).empty());
            scene.expect(17,19);
            CHECK(scene.g.read(scene.actions.value)==Log{19} && !scene.ui.pending());
            Scene replay(20,event,value);
            replay.ui.replay(scene.g.stopRecording());
            CHECK(replay.g.read(replay.actions.value)==Log{19});
        }
    }

    // The first page arrives while a second wheel delta is still deferred.
    // Intermediate publication must not orphan the logical keyboard target.
    Scene burst(40,Policy::Deferred);
    burst.frame();
    burst.ui.route({Tab});
    burst.ui.route({PageDown});
    CHECK(focused(burst.frame())=="items/0");
    burst.ui.route({PageDown,0,0,false,true});
    burst.ui.route({Enter});
    CHECK(focused(burst.frame())=="items/3");
    burst.expect(6,6);
    burst.expect(6,6);
    CHECK(burst.g.read(burst.actions.value)==Log{6});
}

void stableKeys() {
    Graph g;
    Column ui(g,{0,0});
    auto query=ui.textField("query","查询");
    auto model=g.source("model",ListModel({{44,"A"},{3,"B"},{0,"C"},{99,"D"},{8,"E"}}));
    auto list=ui.keyedList("rows",{20},2);
    auto first=g.fold<Index>("first",Index{0},std::plus<Index>{});
    auto selected=g.fold<Index>("selected",Index{-1},[](Index,Index key){return key;});
    g.wire(list.scroll,first.in);
    g.wire(first.value,list.first);
    g.wire(model,list.items);
    g.wire(list.activate,selected.in);
    auto frame=[&]() -> const Snapshot& {return ui.update(250,180);};
    frame();
    ui.route({Tab});
    ui.editText({EditKind::Compose,"lan"});
    ui.route({ArrowDown});
    CHECK(focused(frame())=="query" && g.read(query.value).empty());
    ui.route({Cancel});
    ui.route({ArrowDown});
    CHECK(focused(frame())=="rows/44");
    ui.route({ArrowUp});
    CHECK(focused(frame())=="query");
    ui.route({ArrowDown});
    ui.route({PageDown});
    CHECK(focused(frame())=="rows/0");
    ui.route({ArrowDown});
    ui.route({Enter});
    CHECK(focused(frame())=="rows/99" && g.read(selected.value)==99);
    ui.route({ListEnd});
    ui.route({Enter});
    // Replaced before publication. The new key at the same offset cannot receive Enter.
    g.set(model,ListModel({{44,"A"},{3,"B"},{0,"C"},{99,"D"},{7,"G"}}));
    CHECK(focused(frame())=="rows/99" && !ui.pending());
    CHECK(g.read(selected.value)==99);
    ui.route({ListHome});
    ui.route({Enter});
    ui.route({Blur});
    CHECK(focused(frame()).empty() && !ui.pending() && g.read(selected.value)==99);
    CHECK(ui.focus(ui.snapshot().rows.at(1).id));
    ui.route({ListEnd});
    CHECK(focused(frame())=="rows/7");
    ui.route({Enter});
    frame();
    CHECK(g.read(selected.value)==7);
    ui.route({ListHome});
    frame();
    ui.route({ListEnd});
    ui.route({Enter});
    g.set(model,ListModel({{44,"A"},{3,"B"},{0,"C"},{7,"G"},{99,"D"}}));
    CHECK(focused(frame())=="rows/7");
    frame();
    CHECK(g.read(selected.value)==7);
}

void typeAndNavigate() {
    Graph g;
    Column ui(g,{0,0});
    auto query=ui.textField("query","Search");
    auto all=ListModel({{5,"green"},{27,"blue"},{31,"orange"}});
    auto filter=g.map<std::string,ListModel>("filter",[all](const std::string& q) {
        return all.filter([&](const auto& item){return item.label.find(q)!=std::string::npos;});
    });
    auto list=ui.keyedList("results");
    auto selected=g.fold<Index>("selected",Index{-1},[](Index,Index key){return key;});
    g.wire(query.value,filter.in);
    g.wire(filter.out,list.items);
    g.wire(g.source<Index>("first",0),list.first);
    g.wire(list.activate,selected.in);
    auto frame=[&]() -> const Snapshot& {return ui.update(250,180);};
    frame();
    ui.route({Tab});
    ui.editText({EditKind::Insert,"no match"});
    ui.route({ArrowDown});
    ui.route({Enter});
    CHECK(focused(frame())=="query" && g.read(selected.value)==-1 && !ui.pending());
    for (auto [text,key]:{std::pair{"blue",27},std::pair{"orange",31}}) {
        ui.editText({EditKind::SelectAll});
        ui.editText({EditKind::Insert,text});
        ui.route({ArrowDown});
        ui.route({Enter});
        CHECK(focused(frame())=="results/"+std::to_string(key));
        frame();
        CHECK(g.read(selected.value)==key && !ui.pending());
        ui.route({ArrowUp});
        CHECK(focused(frame())=="query");
    }
}

void pendingEntry() {
    for (auto policy:{Policy::Immediate,Policy::Batched,Policy::Deferred}) {
        Graph g;
        Column ui(g,{0,0});
        auto field=ui.textField("query","Search");
        auto list=ui.virtualList("results",20,[](Index i){return std::to_string(i);},{20},3);
        auto first=g.fold<Index>("first",Index{0},std::plus<Index>{});
        auto log=g.fold<Index>("log",Log{},[](Log a,Index i){a.push_back(i);return a;});
        g.wire(list.scroll,first.in,policy);
        g.wire(first.value,list.first,policy);
        g.wire(list.activate,log.in);
        ui.bindSearch(field.value,list.activate);
        auto frame=[&]{return focused(ui.update(240,180));};
        auto enter=[&] {
            CHECK(ui.focusSearch() && ui.editText({EditKind::Insert,"山"}));
            ui.route({ArrowDown});
        };
        frame();
        enter();
        ui.route({ArrowDown}); ui.route({ArrowUp}); ui.route({ArrowUp});
        CHECK(frame()=="query" && !ui.pending());
        enter();
        ui.route({ListEnd}); ui.route({Enter}); ui.route({Cancel});
        CHECK(frame()=="query" && !ui.pending() && g.read(log.value).empty());
        enter();
        ui.route({ListEnd}); ui.route({ListHome}); ui.route({ArrowDown});
        ui.route({Space}); ui.route({ArrowDown}); ui.route({Enter});
        ui.route({Enter,0,0,false,true});
        CHECK(frame()=="results/2" && g.read(first.value)==0);
        CHECK(frame()=="results/2" && (g.read(log.value)==Log{1,2}) && !ui.pending());
        enter();
        ui.route({Enter}); ui.route({ListEnd}); ui.route({ArrowUp}); ui.route({Enter});
        CHECK(frame()=="results/0" && ui.pending());
        if (policy==Policy::Deferred) {
            CHECK(frame()=="results/0" && ui.pending());
            CHECK(frame()=="results/0" && ui.pending());
        }
        CHECK(frame()=="results/18" && (g.read(log.value)==Log{1,2,0}));
        CHECK(frame()=="results/18" && (g.read(log.value)==Log{1,2,0,18}) && !ui.pending());
    }
}

void searchShortcut() {
    struct Search {
        Graph g;
        Column ui{g,{0,0}};
        TextField query=ui.textField("query","搜索","蓝🍵");
        ListPorts list=ui.virtualList("results",1'000'000,[](Index n){return std::to_string(n);},{20},2);
        Fold<Index,Index> first=g.fold<Index>("first",Index{0},std::plus<Index>{});
        Fold<Index,Log> log=g.fold<Index>("log",Log{},[](Log a,Index i){a.push_back(i);return a;});
        Search() {
            g.wire(list.scroll,first.in,Policy::Deferred);
            g.wire(first.value,list.first);
            g.wire(list.activate,log.in);
        }
        const Snapshot& frame() { return ui.update(320,150); }
    } s,copy;
    auto& ui=s.ui;
    ui.bindSearch(s.query.value,s.list.activate);
    CHECK(!ui.focusSearch());
    ui.record(true);
    s.frame();
    CHECK(ui.focusSearch());
    auto& r=s.frame().rows.at(0);
    CHECK(r.focused && r.editor->anchor==0 && r.editor->caret==2);
    CHECK(ui.editText({EditKind::Compose,"lan"}) && !ui.focusSearch());
    CHECK(s.frame().rows[0].editor->preedit=="lan");
    ui.route({Cancel});
    ui.route({ArrowDown});
    ui.route({ListEnd});
    ui.route({Enter});
    CHECK(ui.focusSearch());
    CHECK(focused(s.frame())=="query");
    CHECK(focused(s.frame())=="query" && s.g.read(s.first.value)==999998);
    CHECK(s.g.read(s.log.value).empty() && !ui.pending());
    ui.route({Down,20,50});
    CHECK(ui.captured() && !ui.focusSearch());
    ui.route({Up,20,50});
    CHECK(focused(s.frame())=="results/999998");
    CHECK(ui.focusSearch());
    CHECK(ui.editText({EditKind::Insert,"中国"}));
    ui.route({ArrowDown});
    ui.route({Enter});
    // Select all includes the queued insertion and cancels the pending entry.
    CHECK(ui.focusSearch() && ui.editText({EditKind::Insert,"茶"}));
    CHECK(focused(s.frame())=="query" && !ui.pending());
    CHECK(s.g.read(s.query.value)=="茶" && s.g.read(s.log.value)==Log{999998});
    auto tape=s.g.stopRecording();
    CHECK(tape.find("\nfocus 1\ntext 7 ")!=tape.npos);
    // The replay graph has no shortcut binding.
    copy.ui.replayBytes(tape);
    CHECK(copy.ui.inspect(true)==ui.inspect(true) && !copy.ui.focusSearch());
}

void searchScopes() {
    Graph g;
    Column ui(g,{0,0});
    auto field=ui.mount("first",[](Graph& child,Column& c) {
        return child.expose(c.textField("query","Q","old").value);
    });
    auto other=ui.textField("other","Q","other");
    auto items=ui.mount("items",[](Graph& child,Column& c) {
        auto list=c.virtualList("list",1,[](Index){return "row";});
        child.wire(child.source<Index>("index",0),list.first);
        return child.expose(list.activate);
    });
    auto empty=ui.virtualList("empty",0,[](Index){return "";});
    g.wire(g.source<Index>("offset",0),empty.first);
    ui.button("unrelated","button");
    ui.bindSearch(field.ports,items.ports);
    ui.bindSearch(other.value,empty.activate);
    auto frame=[&]() -> const Snapshot& {return ui.update(320,280);};
    frame();
    CHECK(!ui.focusSearch()); // two queries, no focus
    ui.route({Tab});
    ui.route({Tab});
    CHECK(ui.focusSearch() && focused(frame())=="other");
    ui.route({Tab});
    CHECK(focused(frame())=="items/list/0");
    ui.pushFocus(items.scope);
    CHECK(!ui.focusSearch());
    ui.popFocus();
    CHECK(ui.focusSearch() && focused(frame())=="first/query");
    ui.route({Tab,0,0,true});
    CHECK(focused(frame())=="unrelated" && !ui.focusSearch());
    ui.edit([&]{g.unmount(field.scope);});
    frame();
    CHECK(ui.focus(ui.snapshot().rows.at(1).id) && !ui.focusSearch());
    ui.edit([&]{ui.bindSearch(other.value,items.ports);});
    CHECK(ui.focusSearch() && focused(frame())=="other");
    ui.route({Blur});
    CHECK(ui.focusSearch() && focused(frame())=="other"); // two lists, one query
}

void blockedAndUnmounted() {
    Graph g;
    Column ui(g,{0,0});
    auto offset=g.source<Index>("offset",0);
    auto selected=g.fold<Index>("last",Index{-1},[](Index,Index key){return key;});
    auto mod=ui.mount("modal",[](Graph& child,Column& c){
        auto rows=c.virtualList("rows",30,[](Index i){return std::to_string(i);},{20},2);
        child.expose(rows.first);
        child.expose(rows.activate);
        return rows;
    });
    g.wire(offset,mod.ports.first);
    auto wire=g.wire(mod.ports.activate,selected.in);
    auto fallback=g.events<Index>("fallback");
    ui.button("outside","Outside");
    auto frame=[&]() -> const Snapshot& {return ui.update(300,160);};
    frame();
    ui.pushFocus(mod.scope);
    ui.route({ListEnd});
    ui.route({Enter});
    CHECK(focused(frame())=="modal/rows/0" && !ui.pending() && g.read(selected.value)==-1);
    ui.route({ListEnd});
    ui.route({Enter});
    ui.edit([&]{g.disconnect(wire);g.wire(fallback,selected.in);g.unmount(mod.scope);});
    CHECK(focused(frame())=="outside" && !ui.pending() && g.read(selected.value)==-1);
}
}
int main() try {
    batches();
    edges();
    deferred();
    stableKeys();
    typeAndNavigate();
    pendingEntry();
    searchShortcut();
    searchScopes();
    blockedAndUnmounted();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
