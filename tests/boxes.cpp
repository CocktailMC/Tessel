#include <tessel/boxes.hpp>
#include <tessel/counter_panel.hpp>
#include <tessel/paint.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>

using namespace tessel;
using enum InputKind;
using Index=std::int64_t;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while(false)
template<class F> void reject(F f) {
    try { f(); } catch (const std::logic_error&) { return; }
    throw std::runtime_error("invalid layout accepted");
}
const RowSnapshot& row(const Snapshot& view,const std::string& key) {
    auto it=std::ranges::find(view.rows,key,&RowSnapshot::key);
    if (it==view.rows.end()) throw std::runtime_error("missing row "+key);
    return *it;
}
void rect(const Snapshot& view,const std::string& key,float x,float y,float w,float h) {
    auto b=row(view,key).bounds;
    CHECK(b.x==x && b.y==y && b.w==w && b.h==h);
}

void sizing() {
    Graph g;
    Column ui(g,{5,5});
    auto height=g.source("height",20.f);
    ui.text("header","Header",{32,16,0,5});
    ui.bindHeight("header",height);
    for (auto key:{"side","mid","end","bottom"}) ui.text(key,key);
    ui.setBoxes(Box::column({
        Box::item("header"),
        Box::row({Box::item("side").fixed(40),Box::item("mid").flex(1,10,30),
                  Box::item("end").flex(2,10)}).gap(10).flex(),
        Box::item("bottom").fixed(15)
    }));
    auto first=ui.update(230,150);
    rect(first,"header",5,10,220,20);
    rect(first,"side",5,35,40,90);
    rect(first,"mid",55,35,30,90);
    rect(first,"end",95,35,130,90);
    rect(first,"bottom",5,130,220,15);
    ui.update(230,150);
    CHECK(ui.stats().layoutPasses==1);
    g.set(height,30.f);
    auto& second=ui.update(230,150);
    CHECK(ui.stats().layoutPasses==2 && ui.stats().reused==1);
    rect(second,"mid",55,45,30,80);
    rect(first,"mid",55,35,30,90);
    auto& small=ui.update(120,150);
    rect(small,"mid",55,45,20,80);
    rect(small,"end",85,45,30,80);
    auto& tiny=ui.update(65,55);
    rect(tiny,"side",5,45,40,0);
    rect(tiny,"mid",55,45,5,0);
    rect(tiny,"end",60,45,0,0);
    for (auto& r:ui.update(0,0).rows) CHECK(!r.bounds.w && !r.bounds.h && !r.drawing);
}

void grid() {
    Graph g;
    Column ui(g,{0,2});
    ui.text("a","A",{8});
    ui.text("b","B",{10});
    ui.text("c","C",{20});
    ui.text("d","D",{4});
    ui.text("e","E",{6});
    ui.setBoxes(Box::column({Box::grid(2,{Box::item("a"),Box::item("b"),
        Box::row({Box::item("c"),Box::item("d")})}).gap(4),Box::item("e")}));
    auto& v=ui.update(104,80);
    rect(v,"a",0,0,50,10);
    rect(v,"b",54,0,50,10);
    rect(v,"c",0,14,24,20);
    rect(v,"d",26,14,24,20);
    rect(v,"e",0,36,104,6);
    auto& small=ui.update(3,22);
    rect(small,"b",3,0,0,10);
    rect(small,"d",0,14,0,8);
    rect(small,"e",0,22,3,0);
}

struct Panels {
    Graph g;
    Column ui{g,{0,4}};
    Instance<CounterPanel::Ports> a=ui.mount("a",CounterPanel{"A"});
    Instance<CounterPanel::Ports> b=ui.mount("b",CounterPanel{"B",10});
    Button reset=ui.button("reset","Reset");
    static Box panel(std::string key) {
        return Box::column({Box::item(key+"/title"),Box::item(key+"/total"),Box::item(key+"/plus")});
    }
    Panels() {
        g.wire(reset.activate,a.ports.reset);
        g.wire(reset.activate,b.ports.reset);
        ui.setBoxes(Box::column({Box::row({panel("a"),panel("b")}),Box::item("reset")}));
    }
    const Snapshot& update(int w=404) { return ui.update(w,200); }
};

void interaction() {
    Panels p,copy;
    auto& ui=p.ui;
    ui.record(true);
    auto initial=p.update();
    rect(initial,"b/plus",204,94,200,48);
    rect(initial,"reset",0,146,404,48);
    ui.route({Down,202,112});
    CHECK(!ui.captured());
    ui.route({Down,290,112});
    CHECK(ui.captured());
    ui.route({Up,100,112});
    p.update();
    CHECK(p.g.read(p.b.ports.value)==10);
    ui.route({Down,290,112});
    ui.route({Up,290,112});
    ui.route({Tab,0,0,true});
    ui.route({Enter});
    CHECK(row(p.update(),"a/plus").focused);
    CHECK(p.g.read(p.a.ports.value)==1 && p.g.read(p.b.ports.value)==11);
    CHECK(ui.stats().layoutPasses==1);
    ui.route({Down,290,112});
    p.update(0);
    CHECK(!ui.captured());
    ui.route({Up,290,112});
    p.update();
    CHECK(p.g.read(p.b.ports.value)==11);
    copy.ui.replay(p.g.stopRecording());
    CHECK(ui.inspect(true)==copy.ui.inspect(true));
    CHECK(svg(ui.snapshot())==svg(copy.ui.snapshot()));
    CHECK(ui.invoke("reset"));
    p.update();
    CHECK(p.g.read(p.a.ports.value)==0 && p.g.read(p.b.ports.value)==10);
}

void lifecycle() {
    Panels p;
    auto id=row(p.update(),"a/plus").id;
    p.ui.pushFocus(p.b.scope);
    CHECK(!p.ui.invoke(id));
    p.ui.popFocus();
    p.ui.edit([&]{p.g.unmount(p.a.scope);});
    rect(p.update(),"b/plus",0,94,404,48);
    CHECK(!p.ui.invoke(id));
    p.ui.edit([&]{
        p.a=p.ui.mount("a",CounterPanel{"New",7});
        p.g.wire(p.reset.activate,p.a.ports.reset);
    });
    rect(p.update(),"a/plus",0,94,200,48);
    CHECK(!p.ui.invoke(id));
    auto revision=p.g.revision();
    reject([&]{p.ui.edit([&]{p.ui.text("extra","X");});});
    CHECK(p.g.revision()==revision);
    reject([&]{p.ui.edit([&]{p.ui.setBoxes(Box::item("reset"));});});
    rect(p.update(),"b/plus",204,94,200,48);
    p.ui.edit([&]{
        p.ui.text("extra","X");
        p.ui.setBoxes(Box::row({Panels::panel("a"),Panels::panel("b"),Box::item("reset"),Box::item("extra")}));
    });
    rect(p.update(),"extra",306,0,98,200);
}

void lists() {
    Graph g;
    Column ui(g,{0,0});
    for (std::string key:{"a","b"}) {
        auto list=ui.virtualList(key,1'000'000,[](Index i){return std::to_string(i);},{20});
        auto pos=g.fold<Index>(key+"Pos",Index{0},std::plus<Index>{});
        g.wire(pos.value,list.first);
        g.wire(list.scroll,pos.in);
    }
    ui.setBoxes(Box::row({Box::item("a"),Box::item("b")}).gap(10));
    CHECK(ui.update(410,85).rows.size()==10 && ui.stats().generated==10);
    ui.route({Scroll,205,60,false,false,20});
    ui.route({Scroll,280,60,false,false,100});
    auto& v=ui.update(410,85);
    rect(v,"a/0",0,0,200,20);
    rect(v,"b/104",210,80,200,5);
    CHECK(ui.stats().layoutPasses==1 && ui.stats().generated==5 && ui.stats().reused==5);
}

void fractionalTracks() {
    Graph g;
    Column ui(g,{0,0});
    for (auto key:{"a","b","c","d"}) ui.button(key,key);
    ui.setBoxes(Box::row({Box::item("a").flex(1,0,50),Box::item("b").flex(2),
                          Box::item("c").flex(3),Box::item("d").flex(4)}));
    // Reference edges are cumulative. Once A reaches 50 the surplus
    // belongs to the other three tracks in a 2:3:4 ratio.
    for (int w=0;w<=1024;++w) {
        const auto& rows=ui.update(w,64).rows;
        double a=std::min(50.,w/10.);
        double unit=(w-a)/9;
        double edges[]{0,a,a+unit*2,a+unit*5,double(w)};
        float last=0;
        for (int i=0;i<4;++i) {
            auto r=rows[i].bounds;
            CHECK(r.x==last && r.w>=0 && std::floor(r.w)==r.w);
            last=r.x+r.w;
            CHECK(std::abs(last-edges[i+1])<=0.50001);
        }
        CHECK(last==w);
    }
    ui.edit([&]{
        ui.setBoxes(Box::row({Box::item("a").flex(1e30f,0,20),Box::item("b").flex(1e-30f),
                              Box::item("c").fixed(30),Box::item("d").fixed(0)}));
    });
    auto& view=ui.update(100,50);
    rect(view,"b",20,0,50,50);
    CHECK(!row(view,"d").canInvoke());
    // The second edge is 81.499995... . Rounding x and width separately
    // to float before summing used to give B and C a shared hit pixel.
    ui.edit([&]{
        ui.setBoxes(Box::row({Box::item("a").flex(2.36f),Box::item("b").flex(5.72f),
                              Box::item("c").flex(56.56f),Box::item("d").fixed(0)}));
    });
    auto& narrow=ui.update(652,48);
    rect(narrow,"b",24,0,57,48);
    rect(narrow,"c",81,0,571,48);
    ui.route({Down,81,24});
    CHECK(row(ui.update(652,48),"c").pressed);
}

void compatibleLayout() {
    Graph g;
    Column ui(g,{8,6});
    ui.text("caption","Caption",{24});
    ui.textField("entry","Name");
    ui.setBoxes(Box::row({Box::item("caption"),Box::item("entry")}));
    ui.setLayout([](int,int,std::span<ct_rect> boxes){
        CHECK(boxes[0].x==8 && boxes[0].w==184 && boxes[1].y==38);
    });
    rect(ui.update(200,100),"entry",8,38,184,42);
    ui.edit([&]{
        ui.setBoxes(Box::row({Box::item("caption").fixed(48),Box::item("entry")}));
    });
    rect(ui.update(200,100),"entry",62,8,130,84);
    ui.route({Down,120,40});
    ui.route({Up,120,40});
    CHECK(ui.editText({EditKind::Compose,"le"}));
    auto& v=ui.update(260,100);
    CHECK(row(v,"entry").focused && row(v,"entry").editor->preedit=="le");
    CHECK(ui.editText({EditKind::Insert,"乐"}));
    CHECK(row(ui.update(260,100),"entry").text=="乐");
}

void validation() {
    Graph g;
    Column ui(g);
    ui.text("a","A");
    ui.text("b","B");
    reject([&]{ui.setBoxes(Box::item("a"));});
    reject([&]{ui.setBoxes(Box::column({Box::item("a"),Box::item("c")}));});
    reject([&]{ui.setBoxes(Box::row({Box::item("a"),Box::item("a"),Box::item("b")}));});
    reject([&]{Box::column({});});
    reject([&]{Box::item("");});
    reject([&]{Box::grid(0,{Box::item("a")});});
    reject([&]{Box::grid(2,{Box::item("a").flex()});});
    reject([&]{Box::item("a").fixed(-1);});
    reject([&]{Box::item("a").gap(3);});
    reject([&]{Box::item("a").flex(0);});
    reject([&]{Box::item("a").flex(1,4,2);});
    reject([&]{Box::item("a").flex(std::numeric_limits<float>::infinity());});
    reject([&]{Box::row({Box::item("a")}).gap(std::numeric_limits<float>::quiet_NaN());});
    ui.setBoxes(Box::row({Box::item("a"),Box::item("b")}));
    reject([&]{ui.setBoxes(Box::item("a"));});
    rect(ui.update(140,120),"b",74,16,50,88);
    reject([&]{ui.setBoxes(Box::row({Box::item("a"),Box::item("b")}));});
}

int main() try {
    sizing();
    grid();
    interaction();
    lifecycle();
    lists();
    fractionalTracks();
    compatibleLayout();
    validation();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
