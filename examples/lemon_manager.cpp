// Read-only migration sample. The GUI consumes a value snapshot, never the
// game directory or a credential. See examples/lemon_snapshot.py.
#include <tessel/boxes.hpp>
#include <tessel/model_position.hpp>
#include <tessel/paint.hpp>
#ifdef TESSEL_LEMON_GUI
#include <tessel/native.hpp>
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <set>

namespace {
using namespace tessel;
using Index=std::int64_t;
constexpr int width=920,height=580;
constexpr std::array fields{"saves","mods","resourcepacks","shaderpacks"};
constexpr std::array titles{"存档","Mods","资源包","光影"};
constexpr auto demo=R"(lemon-instances-v1
instance 海岛生存
label 1.21.4  ·  Fabric
saves 海岛小镇
saves 红石试验场
saves 南方群岛
mods map-overlay.jar
mods lighting.jar
resourcepacks 清晨.zip
shaderpacks 柔光.zip
instance 建筑工坊
label 1.21.1  ·  NeoForge
saves 林间车站
mods building-tools.jar
resourcepacks 石材与木纹.zip
instance 原版测试
label 1.20.4  ·  Vanilla
instance 多人联机
label 1.21.5  ·  Fabric
mods voice.jar
)";

struct Catalog {
    struct Instance {
        std::string name, label;
        std::array<ListModel,4> contents{};
    };
    std::vector<Instance> instances;
    ListModel names;
    explicit Catalog(const ListModel& lines) {
        if (!lines.size() || lines.at(0).label!="lemon-instances-v1")
            throw std::invalid_argument("expected a lemon-instances-v1 catalog");
        std::vector<ListItem> namesList;
        std::set<std::string> seen;
        std::array<std::vector<ListItem>,4> groups;
        auto flush=[&] {
            if (instances.empty()) return;
            auto& entry=instances.back();
            for (std::size_t i=0;i<groups.size();++i) {
                entry.contents[i]=ListModel(std::move(groups[i]));
                groups[i].clear();
            }
        };
        for (std::size_t i=1;i<lines.size();++i) {
            auto& line=lines.at(i);
            auto split=line.label.find(' ');
            auto error=[&]{return std::invalid_argument("invalid catalog line "+std::to_string(i+1));};
            if (split==std::string::npos || split+1==line.label.size()) throw error();
            auto key=line.label.substr(0,split);
            auto value=line.label.substr(split+1);
            if (key=="instance") {
                if (!seen.insert(value).second) throw error();
                flush();
                instances.push_back({value,{}});
                namesList.push_back({std::uint32_t(instances.size()),std::move(value)});
            } else if (instances.empty()) throw error();
            else if (key=="label" && instances.back().label.empty())
                instances.back().label=std::move(value);
            else {
                auto field=std::ranges::find(fields,key);
                if (field==fields.end()) throw error();
                // Different categories may contain the same text. Never recycle
                // a focused row ID across a category or instance switch.
                groups[field-fields.begin()].push_back({line.key,std::move(value)});
            }
        }
        flush();
        names=ListModel(std::move(namesList));
    }
};

void line(Painter& p,const RowSnapshot& row) {
    auto b=row.bounds;
    auto top=std::round(std::max(0.f,(b.h-row.pixels*1.4f)/2));
    p.singleLine({b.x,b.y+top,b.w,b.h-top},row.text,row.pixels,row.color);
}
void choice(Painter& p,const RowSnapshot& row) {
    auto b=row.bounds;
    if (row.focused) p.rounded({b.x-2,b.y-2,b.w+4,b.h+4},0x12746a,9);
    p.rounded(b,row.pressed ? 0xc5e3d9 : row.hovered ? 0xe1f1eb : 0xffffff,7);
    if (b.w>24 && b.h>21)
        p.singleLine({b.x+12,b.y+8,b.w-24,b.h-8},row.text,row.pixels,0x193f40);
}

struct Browser {
    Graph g;
    Column ui{g,{24,10}};

    EventOut<Index> list(std::string key,ValueOut<ListModel> data) {
        auto rows=ui.keyedList(key,{40,16});
        auto pos=g.mount(key+"Scroll",ModelPosition{}).ports;
        g.wire(data,rows.items);
        g.wire(data,pos.items);
        g.wire(rows.scroll,pos.scroll);
        g.wire(pos.first,rows.first);
        ui.setPaint(key,choice);
        return rows.activate;
    }
    ValueOut<Index> categories() {
        auto button=[&](int i){
            auto b=ui.button(fields[i],titles[i],{42,16});
            ui.setPaint(fields[i],[](Painter& p,const RowSnapshot& r){
                auto box=r.bounds;
                bool active=r.focused || r.pressed;
                p.rounded(box,active ? 0x11665f : r.hovered ? 0xcce5dc : 0xdfeee8,8);
                if (box.h>14) p.singleLine({box.x,box.y+9,box.w,box.h-9},r.text,16,
                                          active ? 0xffffff : 0x175d55,true);
            });
            auto select=g.filterMap<Unit,Index>(std::string(fields[i])+"Choice",[i](Unit){return Index(i);});
            g.wire(b.activate,select.in);
            return select.out;
        };
        auto merge=[&](const char* name,EventOut<Index> a,EventOut<Index> b) {
            auto m=g.merge<Index>(name);
            g.wire(a,m.left);
            g.wire(b,m.right);
            return m.out;
        };
        // Keep all button paths at the same event depth.
        auto a=button(0),b=button(1),c=button(2),d=button(3);
        auto first=merge("first",a,b);
        auto second=merge("second",c,d);
        auto tabs=g.fold<Index>("category",Index{0},[](Index,Index i){return i;});
        g.wire(merge("all",first,second),tabs.in);
        return tabs.value;
    }

    explicit Browser(std::shared_ptr<const Catalog> catalog) {
        ui.text("title","Lemon   /   版本管理",{40,23,0x133c3d});
        ui.setPaint("title",[](Painter& p,const RowSnapshot& r) {
            auto b=r.bounds;
            if (b.h<40 || b.w<58) return line(p,r);
            p.rounded({b.x,b.y+1,38,38},0x18483f,11);
            p.rounded({b.x+8,b.y+14,22,16},0xf6df6a,8);
            p.rounded({b.x+18,b.y+7,10,5},0x9cd3ad,2);
            p.singleLine({b.x+51,b.y+4,b.w-51,b.h-4},r.text,r.pixels,r.color);
        });
        ui.text("mode","只读预览",{30,14});
        ui.setPaint("mode",[](Painter& p,const RowSnapshot& r){
            auto b=r.bounds;
            if (b.h<16) return;
            p.rounded({b.x,b.y+4,b.w,b.h-8},0xe7efc7,16);
            p.singleLine({b.x,b.y+10,b.w,b.h-10},r.text,14,0x3e5c28,true);
        });

        auto summary=ui.textLabel("matches",{32,16,0x11665f});
        auto query=ui.textField("search","搜索实例");
        auto hits=g.combine<ListModel,std::string,ListModel>("filter",ListMatcher{});
        auto count=g.map<ListModel,std::string>("count",[](const ListModel& m){
            return m.size() ? "搜索实例    ·    "+std::to_string(m.size()) : "没有匹配的实例";
        });
        g.wire(g.source("source",catalog->names),hits.left);
        g.wire(query.value,hits.right);
        g.wire(hits.out,count.in);
        g.wire(count.out,summary);
        auto activate=list("instances",hits.out);
        ui.bindSearch(query.value,activate);
        auto selected=g.fold<Index>("selected",Index{catalog->names.size() ? 1 : 0},[](Index,Index i){return i;});
        g.wire(activate,selected.in);
        auto title=g.map<Index,std::string>("titleText",[catalog](Index i){
            if (!i) return std::string("尚未安装实例");
            auto& item=catalog->instances.at(i-1);
            return item.label.empty() || item.label==item.name ? item.name : item.name+"    /    "+item.label;
        });
        g.wire(selected.value,title.in);
        g.wire(title.out,ui.textLabel("instance",{32,18}));
        auto category=categories();
        auto data=g.combine<Index,Index,ListModel>("detail",[catalog](Index i,Index tab){
            return i ? catalog->instances.at(i-1).contents.at(tab) : ListModel{};
        });
        g.wire(selected.value,data.left);
        g.wire(category,data.right);
        auto status=g.combine<Index,ListModel,std::string>("status",[](Index tab,const ListModel& m){
            return std::string(titles.at(tab))+"    ·    "+std::to_string(m.size())+" 项";
        });
        g.wire(category,status.left);
        g.wire(data.out,status.right);
        g.wire(status.out,ui.textLabel("section",{28,15,0x11665f}));
        auto choose=list("contents",data.out);
        ui.bindSearch(query.value,choose);
        auto chosen=g.resetFold<ListModel,Index,Index>("chosen",[](const ListModel&){return Index{0};},
            [](Index,Index key){return key;});
        g.wire(data.out,chosen.reset);
        g.wire(choose,chosen.in);
        auto info=g.combine<ListModel,Index,std::string>("footer",[](const ListModel& m,Index key){
            if (key) {
                if (auto i=m.indexOf(std::uint32_t(key))) return "已选    /    "+m.at(*i).label;
            }
            return std::string("按 ↓ 浏览实例，回车选择。按 Ctrl+F 返回搜索框，Ctrl+C 复制当前行。");
        });
        g.wire(data.out,info.left);
        g.wire(chosen.value,info.right);
        g.wire(info.out,ui.textLabel("hint",{28,14,0x47625d}));
        for (auto key:{"matches","instance","section","hint"}) ui.setPaint(key,line);

        ui.setBoxes(Box::column({
            Box::row({Box::item("title"),Box::item("mode").fixed(96)}),
            Box::row({
                Box::column({Box::item("matches"),Box::item("search"),Box::item("instances").flex()}).flex(3,0,320),
                Box::column({Box::item("instance"),
                    Box::grid(4,{Box::item("saves"),Box::item("mods"),Box::item("resourcepacks"),Box::item("shaderpacks")}),
                    Box::item("section"),Box::item("contents").flex()}).flex(7)
            }).gap(24).flex(),
            Box::item("hint")
        }));
    }
};
}

int main(int argc,char** argv) try {
    bool inspect=argc>=2 && std::string_view(argv[1])=="--inspect";
    bool render=argc>=2 && std::string_view(argv[1])=="--svg";
    if (argc<2 || argc>(inspect ? 5 : 3)) {
        std::cerr<<"lemon_manager <font.ttf>|--svg [catalog]\n"
                    "lemon_manager --inspect [catalog [instance [category]]]\n";
        return 2;
    }
    auto catalog=std::make_shared<Catalog>(argc>=3 ? ListModel::fromFile(argv[2]) : ListModel::fromLines(demo));
    Browser browser(catalog);
    auto& ui=browser.ui;
    ui.update(width,height);
    if (inspect) {
        if (argc>=4) {
            std::string name=argv[3];
            auto it=std::ranges::find(catalog->instances,name,&Catalog::Instance::name);
            if (it==catalog->instances.end()) throw std::invalid_argument("unknown instance");
            ui.route({InputKind::Tab});
            ui.editText({EditKind::Insert,name});
            auto& view=ui.update(width,height);
            auto id=std::size_t(it-catalog->instances.begin())+1;
            auto rank=catalog->names.matching(name).indexOf(std::uint32_t(id)).value();
            if (rank) {
                auto first=std::ranges::find_if(view.rows,[](auto& r){return r.key.starts_with("instances/");});
                if (first==view.rows.end() || rank>std::size_t(std::numeric_limits<int>::max()))
                    throw std::runtime_error("cannot reach the requested instance");
                auto b=first->bounds;
                ui.route({InputKind::Scroll,b.x+10,b.y+10,false,false,int(rank)});
                ui.update(width,height);
            }
            ui.route({InputKind::ArrowDown});
            ui.route({InputKind::Enter});
            auto& result=ui.update(width,height);
            auto focused=std::ranges::find(result.rows,true,&RowSnapshot::focused);
            if (focused==result.rows.end() || focused->key!="instances/"+std::to_string(id))
                throw std::runtime_error("instance navigation failed");
        }
        if (argc==5) {
            std::string tab=argv[4];
            if (std::ranges::find(fields,tab)==fields.end() || !ui.invoke(tab))
                throw std::invalid_argument("unknown category");
            ui.update(width,height);
        }
        std::cout<<ui.inspect(true)<<'\n';
    } else if (render) std::cout<<svg(ui.snapshot())<<'\n';
    else {
#ifdef TESSEL_LEMON_GUI
        run("Lemon | 版本管理",width,height,argv[1],ui);
#else
        throw std::runtime_error("build with TESSEL_BUILD_GUI=ON to open a window");
#endif
    }
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
