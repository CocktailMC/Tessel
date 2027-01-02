#include <tessel/paint.hpp>
#include <tessel/search_panel.hpp>
#include "list_gesture.hpp"
#include <iostream>

using namespace tessel;
using enum InputKind;
using Index = std::int64_t;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while(false)

template<class F> void reject(F f) {
    try { f(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("invalid input accepted");
}

struct Scene {
    Graph g;
    Column ui{g,{0,0}};
    ValueOut<ListModel> data = g.source("data",ListModel({{40,"apple"},{3,"pear"},{0,"fruit"}}));
    ValueOut<Index> first = g.source<Index>("first",0);
    ValueOut<std::string> query = g.source("query",std::string{});
    KeyedListPorts list = ui.keyedList("items",{20},3);
    Fold<Index,Index> selected = g.fold<Index>("selected",Index{-1},[](Index,Index key){return key;});
    Scene() {
        auto hits = g.combine<ListModel,std::string,ListModel>("filter",ListMatcher{});
        g.wire(data,hits.left);
        g.wire(query,hits.right);
        g.wire(hits.out,list.items);
        g.wire(first,list.first);
        g.wire(list.activate,selected.in);
        ui.button("next","Next",{20});
    }
    const Snapshot& update() { return ui.update(300,120); }
};

void identity() {
    Scene s;
    auto& ui=s.ui;
    auto original=s.update();
    auto id=original.rows[0].id;
    auto tail=original.rows.back().id;
    CHECK(original.rows.size()==4 && original.rows[2].key=="items/0");
    ui.route({Down,8,10});
    s.g.set(s.data,ListModel({{3,"pear"},{40,"apple"},{0,"fruit"},{UINT32_MAX,"extra"}}));
    auto& moved=s.update();
    CHECK(moved.rows[1].id==id && moved.rows[1].focused && moved.rows[1].pressed);
    CHECK(moved.rows[0].id==original.rows[1].id && moved.rows.back().id==tail);
    CHECK(ui.stats().layoutPasses==1 && ui.stats().reused==2);
    ui.route({Up,8,10}); // release over the replacement must not activate it
    s.update();
    CHECK(!ui.captured() && s.g.read(s.selected.value)==-1);
    ui.route({Enter});
    s.update();
    CHECK(s.g.read(s.selected.value)==40);
    s.g.set(s.data,ListModel({{3,"pear"},{40,"苹果"},{0,"fruit"},{UINT32_MAX,"extra"}}));
    auto& renamed=s.update();
    CHECK(renamed.rows[1].focused && renamed.rows[1].id==id && renamed.rows[1].text=="苹果");
    CHECK(ui.stats().painted==1 && ui.stats().generated==1);
    CHECK(original.rows[0].text=="apple" && svg(original).find("苹果")==std::string::npos);
    ui.route({Down,8,30});
    s.g.set(s.query,std::string("pear"));
    auto& filtered=s.update();
    CHECK(filtered.rows.size()==2 && filtered.rows.back().bounds.y==20);
    CHECK(!ui.captured() && !ui.invoke(id) && !ui.focus(id));
    ui.route({Up,8,30});
    ui.route({Enter});
    CHECK(ui.focus(tail));
    s.g.set(s.query,std::string("no matches"));
    auto& empty=s.update();
    CHECK(empty.rows.size()==1 && empty.rows[0].focused && empty.rows[0].bounds.y==0);
    CHECK(s.g.read(s.selected.value)==40);
    s.g.set(s.query,std::string{});
    s.g.set(s.first,INT64_MAX);
    auto& end=s.update();
    CHECK(end.rows.size()==2 && end.rows[0].id+1==tail && end.rows.back().focused);
    CHECK(ui.invoke("items/4294967295"));
    s.g.set(s.first,Index{-7});
    CHECK(s.update().rows.front().key=="items/3" && s.g.read(s.selected.value)==UINT32_MAX);
}

void recording() {
    Scene s;
    s.ui.record(true);
    s.update();
    s.g.set(s.data,ListModel({{10,"abc:09\n测试"},{11,"测试"},{5,""}}));
    s.g.set(s.query,std::string("测试"));
    s.update();
    CHECK(s.ui.invoke("items/11"));
    s.update();
    auto tape=s.g.stopRecording();
    auto bad=tape;
    auto at=bad.find("11 6:测试");
    CHECK(at!=std::string::npos);
    bad.replace(at,2,"10"); // duplicate key
    Scene replay;
    reject([&]{ replay.ui.replay(bad); });
    CHECK(replay.g.frame()==0 && replay.ui.snapshot().rows.empty());
    replay.ui.replay(tape);
    CHECK(replay.g.read(replay.selected.value)==11);
    CHECK(replay.g.read(replay.data)==s.g.read(s.data));
    CHECK(replay.ui.inspect(true)==s.ui.inspect(true) && svg(replay.ui.snapshot())==svg(s.ui.snapshot()));
}

void storage() {
    reject([]{ ListModel({{7,"x"},{7,"y"}}); });
    std::vector<ListItem> data;
    for (std::uint32_t i=0;i<100000;++i) data.push_back({i,"row "+std::to_string(i)});
    ListModel all(std::move(data));
    auto even = all.filter([](auto& row){return row.key%2==0;});
    auto few = even.filter([](auto& row){return row.key>=99990;});
    CHECK(few.size()==5 && &few.at(1)==&all.at(99992));
    Scene s;
    s.g.set(s.data,all);
    auto& view=s.update();
    CHECK(view.rows.size()==4 && s.ui.stats().generated==3);
    CHECK(s.ui.inspect(true).find("row 99999")==std::string::npos);
    s.g.set(s.query,std::string("9999"));
    auto& filtered=s.update();
    CHECK(filtered.rows[0].key=="items/9999" && filtered.rows[1].key=="items/19999");
    CHECK(s.ui.stats().layoutPasses==1 && s.ui.stats().generated==3);
}

void gesture() {
    Scene s;
    auto& ui=s.ui;
    ui.bindHeight("items",s.g.source<float>("viewport",60));
    s.update();
    CHECK(!detail::ListGesture::pressed(ui));
    ui.route({Down,0,0}); // transparent corner of the row
    CHECK(!detail::ListGesture::pressed(ui));
    ui.route({Down,60,10});
    auto press=detail::ListGesture::pressed(ui);
    CHECK(press && press->pitch==20 && press->matches(ui,60,10));
    ui.route({Cancel});
    s.g.set(s.first,Index{1});
    s.update();
    CHECK(press->matches(ui,60,10));
    s.g.set(s.query,std::string("pear"));
    s.g.set(s.first,Index{0});
    s.update();
    CHECK(!press->matches(ui,60,10));
    ui.route({Down,60,10});
    auto filtered=detail::ListGesture::pressed(ui);
    CHECK(filtered && filtered->matches(ui,60,10));
    // Another one-row slice of the same backing store is a different result.
    s.g.set(s.query,std::string("apple"));
    s.update();
    CHECK(!filtered->matches(ui,60,10));
    CHECK(!ui.captured() && s.g.read(s.selected.value)==-1);
    // A fixed-size viewport still occupies its box with no results.
    ui.route({Down,60,10});
    auto last=detail::ListGesture::pressed(ui);
    CHECK(last && last->matches(ui,60,10));
    s.g.set(s.query,std::string("missing"));
    s.update();
    CHECK(!last->matches(ui,60,10));

    Graph g;
    Column plain(g,{0,6});
    auto list=plain.virtualList("fixed",50,[](Index){return "row";},{24});
    g.wire(g.source<Index>("first",0),list.first);
    plain.button("top","Overlay");
    auto height=g.source<float>("overlay",0);
    plain.bindHeight("top",height);
    plain.setLayout([](int,int,std::span<ct_rect> boxes) {
        boxes[0]={0,0,150,44};
        if (boxes[1].h) boxes[1]={0,0,150,44};
    });
    plain.update(150,100);
    // Press the clipped second row. Its stride includes the full row and gap.
    plain.route({Down,60,37});
    auto clipped=detail::ListGesture::pressed(plain);
    CHECK(clipped && clipped->pitch==30 && clipped->matches(plain,60,27));
    plain.route({Cancel});
    g.set(height,44.f);
    plain.update(150,100);
    CHECK(!clipped->matches(plain,60,37));
    plain.route({Down,60,37});
    CHECK(!detail::ListGesture::pressed(plain));
}

void owners() {
    Graph g;
    Column ui(g,{0,0});
    auto model=g.source("values",ListModel({{9,"A"},{1,"B"}}));
    auto start=g.source<Index>("start",0);
    auto left=ui.mount("left",[](Graph& graph,Column& column){
        auto list=column.keyedList("rows",{20});
        graph.expose(list.items);
        graph.expose(list.first);
        return list;
    });
    auto middle=ui.virtualList("middle",1,[](Index){return "middle";},{20});
    auto right=ui.keyedList("right",{20});
    g.wire(start,left.ports.first);
    g.wire(model,left.ports.items);
    g.wire(start,middle.first);
    g.wire(start,right.first);
    g.wire(model,right.items);
    auto original=ui.update(300,160);
    auto a=original.rows.at(0).id, b=original.rows.at(3).id;
    CHECK(a!=b && ui.focus(b));
    ui.pushFocus(left.scope);
    CHECK(ui.focus(a) && !ui.focus(b));
    g.set(model,ListModel({{1,"B"},{9,"A"}}));
    auto& reversed=ui.update(300,160);
    CHECK(reversed.rows[1].focused && reversed.rows[2].id==original.rows[2].id);
    ui.route({Down,50,30});
    auto drag=detail::ListGesture::pressed(ui);
    CHECK(drag && drag->matches(ui,50,30));
    ui.edit([&]{g.unmount(left.scope);});
    auto& surviving=ui.update(300,160);
    CHECK(surviving.rows.size()==3 && surviving.rows[2].id==b && surviving.rows[2].focused);
    CHECK(!drag->matches(ui,50,30));
    CHECK(!ui.invoke(a) && ui.invoke(b));
}

void lineNumbers() {
    CHECK(ListModel::fromLines("").size()==0);
    CHECK(ListModel::fromLines("\xef\xbb\xbf").size()==0);
    CHECK(ListModel::fromLines("\r\n\n").size()==2);
    auto source=ListModel::fromLines("\xef\xbb\xbf  绿 \r\n\n蓝🍵\n蓝🍵");
    CHECK(source.size()==4 && source.at(0).label=="  绿 " && source.at(1).label.empty());
    auto hits=source.matching("🍵");
    CHECK(hits.size()==2 && hits.at(0).key==3 && hits.at(1).key==4);
    CHECK(hits.at(1).label=="蓝🍵");
    CHECK(&hits.at(1)==&source.at(3));
    CHECK(source.indexOf(3)==2 && hits.indexOf(3)==0 && !hits.indexOf(1));
    CHECK(!source.indexOf(0) && !source.indexOf(UINT32_MAX));
    CHECK(hits.matching("蓝").indexOf(4)==1 && !ListModel{}.indexOf(1));
    CHECK(ListModel::fromLines("1\n\xef\xbb\xbf\n").at(1).label=="\xef\xbb\xbf");
    for (auto bad:{"\r","x\ry","1\t2","a\n\xff\n","a\n\xe2\x80\xa8","b\n\xef\xbb"})
        reject([&]{ ListModel::fromLines(bad); });
}

void longLabels() {
    Graph g;
    Column ui(g,{0,0});
    auto label="目录/A&<茶>/"+std::string(64*1024,'x')+"/末尾🍵.md";
    auto rows=g.source("rows",ListModel({{42,label}}));
    auto panel=ui.mount("results",SearchPanel{});
    auto& p=panel.ports;
    g.wire(rows,p.source);
    g.wire(rows,p.list.items);
    g.wire(g.source<Index>("key",42),p.selected);
    g.wire(g.source<Index>("start",0),p.list.first);
    ui.update(480,200);
    ui.route({Tab});
    auto view=ui.update(480,200);
    CHECK(view.rows[2].focused && view.rows[2].name==label && view.rows[2].text==label);
    CHECK(g.read(p.selection)=="已选第 1 行    "+label);
    CHECK(view.rows[1].name==g.read(p.selection));
    auto picture=svg(view);
    CHECK(picture.size()<4096 && picture.find("Ctrl+C 复制")!=std::string::npos);
    CHECK(picture.find("目录/A&amp;&lt;茶&gt;")!=std::string::npos);
    CHECK(picture.find("…")!=std::string::npos && picture.find("lengthAdjust=")!=std::string::npos);
    CHECK(picture.find("末尾🍵.md")!=picture.rfind("末尾🍵.md"));
    g.set(rows,ListModel({{42,"更新"}}));
    auto next=svg(ui.update(480,200));
    CHECK(next.find("更新")!=std::string::npos && next.find("…")==std::string::npos);
    CHECK(svg(view)==picture);
    ui.update(10,200);
    CHECK(svg(ui.snapshot()).find("Ctrl+C")==std::string::npos);
}

// A painter implementing only the original two primitives gets a fitted
// line without SVG escaping or any dependency on a live module.
std::string paintedLabel(const Snapshot& view,std::size_t index) {
    struct Capture : Painter {
        std::string visible;
        void rounded(ct_rect,std::uint32_t,float) override {}
        void text(ct_rect,const std::string& text,int,std::uint32_t,bool) override { visible=text; }
    } capture;
    paint(capture,{view.width,view.height,view.frame,{view.rows.at(index)}});
    return capture.visible;
}

void summaryCaption() {
    Graph g;
    Column ui(g,{0,0});
    std::string text;
    for (int i=0;i<10000;++i) text+="项目\n";
    auto all=ListModel::fromLines(text);
    auto subset=all.filter([](const ListItem& row){return row.key<=4567;});
    auto source=g.source("source",all);
    auto hits=g.source("hits",subset);
    auto p=ui.mount("panel",SearchPanel{}).ports;
    g.wire(source,p.source);
    g.wire(hits,p.list.items);
    g.wire(g.source<Index>("selected",10000),p.selected);
    g.wire(g.source<Index>("first",0),p.list.first);
    auto check=[&](int width,std::string expected,std::string full) {
        auto& view=ui.update(width,180);
        CHECK(paintedLabel(view,0)==expected);
        CHECK(view.rows[0].name==full && view.rows[0].text==full && g.read(p.summary)==full);
        CHECK(svg(view).find(">"+expected+"</text>")!=std::string::npos);
    };
    std::string full="匹配 4567 行，共 10000 行";
    check(480,full,full);
    check(125,"4567/10000",full);
    auto old=ui.snapshot();
    check(70,"4567 行",full);
    check(40,"4567",full);
    check(32,"…",full);
    check(15,"",full);
    check(88,"4567 行",full);
    CHECK(paintedLabel(ui.snapshot(),1)=="已隐藏…");
    CHECK(ui.snapshot().rows[1].name=="已选第 10000 行（不在结果中）    项目");
    g.set(hits,all);
    check(80,"10000 行","共 10000 行");
    CHECK(paintedLabel(ui.snapshot(),1).starts_with("已选"));
    check(88,"10000 行","共 10000 行");
    CHECK(paintedLabel(ui.snapshot(),1)=="#10000");
    check(50,"10000","共 10000 行");
    check(40,"…","共 10000 行");
    g.set(hits,ListModel{});
    check(82,"没有匹配项","没有匹配项，请尝试其他关键词");
    check(48,"无匹配","没有匹配项，请尝试其他关键词");
    check(36,"0 行","没有匹配项，请尝试其他关键词");
    check(23,"0","没有匹配项，请尝试其他关键词");
    g.set(source,ListModel{});
    check(64,"列表为空","列表为空");
    CHECK(paintedLabel(ui.snapshot(),1)=="…");
    check(48,"空列表","列表为空");
    check(24,"空","列表为空");
    CHECK(paintedLabel(old,0)=="4567/10000");
}

void selectionCaption() {
    struct Scene {
        Graph g;
        Column ui{g,{0,0}};
        std::string path="    目录（不在结果中）/"+std::string(256,'p')+"/末尾&茶.cpp";
        ListModel rows=ListModel({{42,path},{3,"副本"}});
        ValueOut<ListModel> hits=g.source("hits",rows);
        Instance<SearchPanel::Ports> panel=ui.mount("panel",SearchPanel{});
        Scene() {
            auto& p=panel.ports;
            g.wire(g.source("source",rows),p.source);
            g.wire(hits,p.list.items);
            g.wire(g.source<Index>("selected",42),p.selected);
            g.wire(g.source<Index>("first",0),p.list.first);
        }
    } s;
    s.ui.record(true);
    auto initial=s.ui.update(480,200);
    CHECK(svg(initial).find("已选第 1 行…")!=std::string::npos);
    s.g.set(s.hits,s.rows.matching("副本"));
    auto hidden=s.ui.update(480,200);
    auto full="已选第 1 行（不在结果中）    "+s.path;
    CHECK(hidden.rows[1].name==full && hidden.rows[1].text==full);
    CHECK(s.g.read(s.panel.ports.selection)==full);
    auto picture=svg(hidden);
    CHECK(picture.find("已选第 1 行（不在结果中）…")!=picture.npos);
    CHECK(picture.find("末尾&amp;茶.cpp")!=picture.npos);
    auto narrow=svg(s.ui.update(144,200));
    CHECK(narrow.find(">不在结果中…")!=narrow.npos);
    CHECK(s.ui.snapshot().rows[1].name==full);
    auto tape=s.g.stopRecording();
    Scene replay;
    replay.ui.replay(tape);
    CHECK(replay.ui.inspect(true)==s.ui.inspect(true) && svg(replay.ui.snapshot())==narrow);
    s.g.set(s.hits,s.rows);
    CHECK(svg(s.ui.update(480,200))==svg(initial));
    s.ui.edit([&]{s.g.unmount(s.panel.scope);});
    CHECK(s.ui.update(480,200).rows.empty());
    CHECK(svg(hidden)==picture); // no graph reads or references during paint

    auto visible=paintedLabel(hidden,1);
    CHECK(visible.starts_with("已选第 1 行（不在结果中）…"));
    CHECK(visible.ends_with("末尾&茶.cpp"));
}

void searchPanel() {
    Graph g;
    Column ui(g);
    auto rows=g.source("all",ListModel({{0,""},{UINT32_MAX,"A&B"},{3,"A&B"}}));
    auto key=g.source<Index>("key",UINT32_MAX);
    auto start=g.source<Index>("start",0);
    auto panel=ui.mount("results",SearchPanel{});
    auto& p=panel.ports;
    g.wire(rows,p.source);
    g.wire(rows,p.list.items);
    g.wire(key,p.selected);
    g.wire(start,p.list.first);
    auto first=ui.update(480,340);
    CHECK(first.rows.size()==5 && !first.rows[1].canFocus());
    CHECK(first.rows[1].name=="已选第 2 行    A&B" && first.rows[1].name==first.rows[1].text);
    CHECK(first.rows[2].name=="（空行）" && g.read(rows).at(0).label.empty());
    CHECK(g.read(rows).indexOf(0)==0 && g.read(rows).indexOf(UINT32_MAX)==1);
    auto filtered=g.read(rows).matching("A");
    CHECK(filtered.indexOf(UINT32_MAX,1)==0 && !filtered.indexOf(0,0));
    CHECK(filtered.indexOf(UINT32_MAX,2)==0 && filtered.indexOf(UINT32_MAX,SIZE_MAX)==0);
    CHECK(svg(first).find("已选第 2 行    A&amp;B")!=std::string::npos);
    CHECK(ui.inspect().find("已选第")==std::string::npos);
    g.set(key,0);
    auto next=ui.update(480,340);
    CHECK(g.read(p.selection)=="已选第 1 行    （空行）");
    CHECK(next.rows[1].name==g.read(p.selection) && first.rows[1].name!=next.rows[1].name);
    CHECK(ui.stats().painted==1 && ui.stats().reused==4);
    CHECK(svg(ui.update(480,17)).find("svg")!=std::string::npos);
    ui.update(65,340);
    ui.edit([&]{g.unmount(panel.scope);});
    CHECK(ui.update(480,340).rows.empty());
    reject([&]{g.read(p.selection);});
}

int main() try {
    longLabels();
    summaryCaption();
    selectionCaption();
    searchPanel();
    lineNumbers();
    identity();
    recording();
    storage();
    gesture();
    owners();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
