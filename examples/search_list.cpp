#include <tessel/paint.hpp>
#include <tessel/recording.hpp>
#ifdef TESSEL_SEARCH_GUI
#include <tessel/native.hpp>
#endif
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <string_view>
#include <variant>

namespace {
using namespace tessel;
using Index = std::int64_t;
constexpr int width=560, height=620;

// Use line numbers as stable keys so duplicate labels remain independently actionable.
ListModel load(const char* path) {
    if (path) return ListModel::fromFile(path);
    std::vector<ListItem> rows;
    constexpr const char* names[]={"铅笔","钢笔","笔记本","文件夹","橡皮"};
    constexpr const char* colors[]={"浅蓝","绿色","深蓝","红色"};
    rows.reserve(100000);
    for (std::uint32_t i=0; i<100000; ++i)
        rows.push_back({i+1,std::string(colors[i%4])+names[i%5]+"    #"+std::to_string(i+1)});
    return ListModel(std::move(rows));
}

struct Position {
    Index first;
    ListModel rows;
    bool operator==(const Position&) const = default;
};
using Motion=std::variant<ListModel,Index>;

struct Search {
    Graph g;
    Column ui{g,{20,6}};
    Fold<Index,Index> selection=g.fold<Index>("selection",Index{0},[](Index,Index key){return key;});
    explicit Search(const ListModel& all) {
        ui.text("title","列表搜索",{34,23});
        auto query=ui.textField("query","输入关键词筛选",{}, {44,17});
        auto count=ui.number("matches","匹配行数",{32,15});
        auto chosen=ui.number("chosen","已选行号",{32,15});
        auto list=ui.keyedList("items",{38,16});
        auto hits=g.map<std::string,ListModel>("filter",[all,match=ListMatcher{}](const std::string& text){
            return match(all,text);
        });
        auto size=g.map<ListModel,Index>("size",[](const auto& rows){return Index(rows.size());});
        g.wire(query.value,hits.in);
        g.wire(hits.out,list.items);
        g.wire(hits.out,size.in);
        g.wire(size.out,count.value);
        g.wire(list.activate,selection.in);
        g.wire(selection.value,chosen.value);

        // Changes arrive at the next tick. While waiting, show the new results from row zero.
        auto changed=g.changes<ListModel>("changed");
        auto reset=g.filterMap<ListModel,Motion>("reset",[](const ListModel& rows){return Motion{rows};});
        auto wheel=g.filterMap<Index,Motion>("wheel",[](Index lines){return Motion{lines};});
        auto motions=g.merge<Motion>("motions");
        auto position=g.fold<Motion>("position",Position{0,all},[](Position p,const Motion& motion) {
            if (auto rows=std::get_if<ListModel>(&motion)) return Position{0,*rows};
            auto last=std::max<Index>(0,Index(p.rows.size())-1);
            p.first+=std::clamp(std::get<Index>(motion),-p.first,last-p.first);
            return p;
        });
        auto first=g.combine<Position,ListModel,Index>("first",[](const Position& p,const ListModel& rows) {
            return p.rows==rows ? p.first : Index{0};
        });
        g.wire(hits.out,changed.in);
        g.wire(changed.out,reset.in);
        g.wire(list.scroll,wheel.in);
        g.wire(reset.out,motions.left);
        g.wire(wheel.out,motions.right);
        g.wire(motions.out,position.in);
        g.wire(position.value,first.left);
        g.wire(hits.out,first.right);
        g.wire(first.out,list.first);

        ui.setLayout([](int,int h,std::span<ct_rect> boxes) {
            auto& left=boxes[2];
            left.w=std::max(0.f,(left.w-8)/2);
            boxes[3]={left.x+left.w+8,left.y,left.w,left.h};
            auto& results=boxes[4];
            results.y=left.y+left.h+6;
            auto available=std::max(0.f,h-results.y-20);
            if (available>=38) results.h=std::min(results.h,44*std::floor((available+6)/44)-6);
        });
        ui.setPaint("title",[](Painter& p,const RowSnapshot& r) {
            auto b=r.bounds;
            p.text(b,r.name,r.pixels,r.color,false);
            if (b.w>=390 && b.h>8)
                p.text({b.x+b.w-265,b.y+8,265,b.h-8},"↑ ↓ 移动    PgUp / PgDn 翻页    Enter 选中",14,0x446e68,true);
        });
        auto badge=[](Painter& p,const RowSnapshot& r){
            auto rect=r.bounds;
            p.rounded(rect,0xe1efeb,6);
            auto value=r.key=="chosen" && r.text=="0" ? "—" : r.text;
            rect.y+=5;
            rect.h=std::max(0.f,rect.h-5);
            p.text(rect,r.name+"  "+value,r.pixels,0x155c54,true);
        };
        ui.setPaint("chosen",badge);
        ui.setPaint("matches",badge);
        ui.setPaint("items",[](Painter& p,const RowSnapshot& r) {
            auto b=r.bounds;
            if (r.focused) p.rounded({b.x-2,b.y-2,b.w+4,b.h+4},0x16776b,8);
            p.rounded(b,r.pressed ? 0xc0dfda : r.hovered ? 0xdef1ee : 0xffffff,6);
            if (r.focused && b.w>=320 && b.h>=28 && !r.text.empty()) {
                b.w-=96;
                p.text({b.x+b.w,b.y+9,88,b.h-9},"Ctrl+C 复制",13,0x446e68,true);
            }
            if (b.w>24 && b.h>8) p.singleLine({b.x+12,b.y+7,b.w-24,b.h-7},r.text,r.pixels,0x142e31);
        });
    }
    const Snapshot& frame() { return ui.update(width,height); }
    void start() {
        frame();
        ui.route({InputKind::Tab});
        frame();
    }
};

void verify(const char* output) {
    auto all=load(nullptr);
    Search app(all);
    auto& ui=app.ui;
    ui.record(true);
    app.start();
    ui.route({InputKind::Scroll,60,200,false,false,50000});
    if (app.frame().rows.at(4).key!="items/50001") throw std::runtime_error("scroll failed");
    ui.editText({EditKind::Compose,"lan"});
    if (app.frame().rows.at(2).text!="100000") throw std::runtime_error("preedit changed results");
    ui.editText({EditKind::Insert,"蓝"});
    auto& results=app.frame();
    if (results.rows.at(2).text!="50000" || results.rows.at(4).key!="items/1")
        throw std::runtime_error("filter did not reset position");
    ui.route({InputKind::Scroll,60,200,false,false,1});
    app.frame();
    if (ui.snapshot().rows.at(4).key!="items/3") throw std::runtime_error("filtered scroll failed");
    ui.route({InputKind::ArrowDown});
    ui.route({InputKind::Enter});
    app.frame();
    if (app.g.read(app.selection.value)!=3) throw std::runtime_error("wrong selected key");
    ui.route({InputKind::ListEnd});
    if (!app.frame().rows.back().focused || ui.snapshot().rows.back().key!="items/99999")
        throw std::runtime_error("lost end of filtered list");
    ui.route({InputKind::PageUp});
    if (!app.frame().rows.back().focused || ui.snapshot().rows.back().key!="items/99979")
        throw std::runtime_error("wrong filtered page");
    ui.route({InputKind::ListHome});
    app.frame();
    ui.route({InputKind::ArrowUp});
    if (!ui.focusedField()) throw std::runtime_error("cannot return to query");
    ui.editText({EditKind::SelectAll});
    ui.editText({EditKind::Insert,"#99999"});
    auto& single=app.frame();
    if (single.rows.size()!=5 || single.rows.back().key!="items/99999")
        throw std::runtime_error("isolated result failed");
    app.frame();
    Search replay(all);
    auto tape=app.g.stopRecording();
    replay.ui.replay(tape);
    if (replay.ui.inspect(true)!=ui.inspect(true) || svg(replay.ui.snapshot())!=svg(ui.snapshot()))
        throw std::runtime_error("search replay drift");
    if (output) saveNewRecording(output,tape);
    std::cout<<"100000 rows, Chinese composition, filtering, scrolling, selection and replay passed\n";
}
}

int main(int argc,char** argv) try {
    bool check=argc>=2 && std::string_view(argv[1])=="--verify";
    if (check && (argc==2 || (argc==4 && std::string_view(argv[2])=="--record"))) {
        verify(argc==4 ? argv[3] : nullptr);
        return 0;
    }
    bool replay=argc>=2 && std::string_view(argv[1])=="--replay";
    bool record=argc>=2 && std::string_view(argv[1])=="--record";
    int required=replay ? 3 : record ? 4 : 2;
    if (check || argc<required || argc>required+1) {
        std::cerr<<"search_list <font> [lines.txt] | --record <tape> <font> [lines.txt] | --replay <tape> [lines.txt] | --verify [--record <tape>]\n";
        return 2;
    }
    // Give feedback before opening a window. Publication still checks for races.
    if (record && std::filesystem::exists(std::filesystem::symlink_status(argv[2])))
        throw std::runtime_error("cannot save recording, use a new path");
    auto tape=replay ? tessel::loadRecording(argv[2]) : std::string{};
    Search app(load(argc>required ? argv[required] : nullptr));
    if (replay) {
        app.ui.replay(tape);
        std::cout<<svg(app.ui.snapshot());
        return 0;
    }
#ifdef TESSEL_SEARCH_GUI
    if (record) app.ui.record(true);
    app.start();
    run("Tessel Search",width,height,argv[required-1],app.ui);
    if (record) tessel::saveNewRecording(argv[2],app.g.stopRecording());
#else
    throw std::runtime_error("native window requires TESSEL_BUILD_GUI=ON");
#endif
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
