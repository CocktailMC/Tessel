#include "access_text.hpp"
#include <iostream>

using namespace tessel;
using namespace tessel::detail;
#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(#__VA_ARGS__); } while(false)

namespace {
AccessibleText text(std::string value) {
    RowSnapshot row{};
    row.text=std::move(value);
    row.editor=TextView{};
    return AccessibleText(row);
}

void offsets() {
    auto t=text("A中🍵 蓝。 你好！");
    CHECK(t.count==10 && t.character(2)==0x1f375);
    CHECK(t.character(-1)==-1 && t.character(10)==-1);
    CHECK(t.slice(1,3)=="中🍵" && t.slice(7,-1)=="你好！");
    CHECK(t.slice(7,99)=="你好！" && t.slice(-1,1).empty() && t.slice(3,2).empty());
    CHECK(t.rangeAt(2,0)==std::pair{2,3});
    CHECK(t.rangeAt(3,1)==std::pair{0,4});
    CHECK(t.rangeAt(4,1)==std::pair{4,7});
    CHECK(t.rangeAt(5,2)==std::pair{0,7});
    CHECK(t.rangeAt(7,2)==std::pair{7,10});
    CHECK(t.rangeAt(10,3)==std::pair{0,10});
    CHECK(t.rangeAt(-1,0)==std::pair{-1,-1});
    CHECK(text("").rangeAt(0,4)==std::pair{0,0});
    auto longLine=text("开"+std::string(65536,'x')+"é茶🍵尾");
    int n=longLine.count;
    CHECK(longLine.slice(n-4,n-1)=="é茶🍵" && longLine.character(n-2)==0x1f375);
    CHECK(longLine.slice(n-1,-1)=="尾" && longLine.slice(n,n+1).empty());
    CHECK(longLine.slice(1,n-4)==std::string(65536,'x'));

    for (auto before : {"","a","中文","前🍵后","前🍶后","前丵后","前あ后","多字节结尾"}) {
        for (auto after : {"","a","中文","前🍵后","前🍶后","前丵后","前あ后","字节结尾"}) {
            auto a=text(before), b=text(after);
            auto change=b.changeFrom(a);
            auto [start,oldEnd,newEnd,prefix,suffix]=change;
            CHECK(start>=0 && start<=oldEnd && start<=newEnd);
            CHECK(oldEnd<=a.count && newEnd<=b.count);
            CHECK(prefix==a.slice(0,start).size() && suffix==b.slice(newEnd,-1).size());
            CHECK(change.fragment(a.value)==a.slice(start,oldEnd));
            CHECK(change.fragment(b.value)==b.slice(start,newEnd));
            CHECK(a.slice(0,start)+b.slice(start,newEnd)+a.slice(oldEnd,-1)==after);
            if (start<a.count && start<b.count) CHECK(a.character(start)!=b.character(start));
            if (start<oldEnd && start<newEnd) CHECK(a.character(oldEnd-1)!=b.character(newEnd-1));
        }
    }
}

void changedRanges() {
    auto verify=[](std::string left,std::string removed,std::string inserted,std::string right) {
        auto a=text(left+removed+right), b=text(left+inserted+right);
        auto change=b.changeFrom(a);
        int offset=text(left).count;
        CHECK(change.start==offset && change.oldEnd==offset+text(removed).count);
        CHECK(change.newEnd==offset+text(inserted).count);
        CHECK(change.fragment(a.value)==removed && change.fragment(b.value)==inserted);
        auto reverse=a.changeFrom(b);
        CHECK(reverse.start==offset && reverse.oldEnd==change.newEnd && reverse.newEnd==change.oldEnd);
        CHECK(reverse.fragment(b.value)==inserted && reverse.fragment(a.value)==removed);
    };
    // Repeated scalars belong to the common prefix first, including an
    // entire shorter value. Equal bytes inside a scalar are never trimmed.
    verify("茶茶茶","","茶","尾");
    verify("🍵🍵","🍵","","");
    verify("甲","é","中🍵","乙");
    for (int n:{0,1,7,8,9,253,254,255,256,257,511,512,513,65536}) {
        auto run=std::string(n,'a');
        verify(run,"🍵","🍶",run); // shared three-byte prefix
        verify(run+"中","🍵","\u3375",run); // shared trailing bytes
        verify(run,"🍵","🌵",run); // both ends of one scalar match
        verify("文"+run,"a🍵Z","é","日志"+run);
        verify("","新","x",run+"末");
        verify(run+"尾","中","",run);
        verify("🍵","x"+run+"y","字"+run+"Z","末");
    }
}

struct App {
    Graph g;
    Column ui{g};
    TextField field=ui.textField("q","搜索","A中文");
    Button button=ui.button("button","Button");
    std::vector<std::string> inserted;
    App() {
        g.wire(field.inserted,g.effect<std::string>("log",[this](auto s){inserted.push_back(s);}));
    }
    const RowSnapshot& update() { return ui.update(320,200).rows.at(0); }
};

void editAndReplay() {
    App a;
    auto& ui=a.ui;
    ui.record(true);
    auto id=a.update().id;
    auto button=ui.snapshot().rows[1].id;
    CHECK(ui.focus(button));
    a.update();
    CHECK(!setAccessibleText(ui,button,"other"));
    CHECK(!setAccessibleText(ui,id,"a\nb"));
    CHECK(!setAccessibleText(ui,id,"\xff"));
    CHECK(!replaceAccessibleRange(ui,id,1,1,""));
    CHECK(!replaceAccessibleRange(ui,id,2,1,""));
    CHECK(!replaceAccessibleRange(ui,id,1,4,""));
    CHECK(!selectAccessibleText(ui,id,-1,1) && !selectAccessibleText(ui,id,0,4));
    CHECK(!ui.pending() && !ui.focusedField());
    CHECK(selectAccessibleText(ui,id,3,1));
    AccessibleText selection(a.update());
    CHECK(selection.selection()==std::pair{1,3} && selection.caret==1);
    CHECK(ui.focusedField() && ui.focusedField()->id==id);
    CHECK(ui.editText({EditKind::Insert,"🍵"}));
    CHECK(a.update().text=="A🍵");
    CHECK(replaceAccessibleRange(ui,id,1,1,"中文"));
    CHECK(a.g.read(a.field.value)=="A🍵"); // no implicit tick
    CHECK(a.update().text=="A中文🍵" && ui.focusedField()->editor->caret==3);
    CHECK(replaceAccessibleRange(ui,id,1,3,""));
    CHECK(a.update().text=="A🍵" && ui.focusedField()->editor->caret==1);
    CHECK(setAccessibleText(ui,id,"1") && setAccessibleText(ui,id,"长文本"));
    CHECK(a.update().text=="长文本");
    CHECK(setAccessibleText(ui,id,""));
    CHECK(a.update().text.empty());
    CHECK(a.inserted==std::vector<std::string>{"🍵","中文","1","长文本"});
    auto tape=a.g.stopRecording();
    App replay;
    replay.ui.replay(tape);
    CHECK(replay.ui.inspect(true)==ui.inspect(true) && replay.inserted.empty());
}

void isolation() {
    Graph g;
    Column ui(g);
    auto primary=ui.textField("primary","First","A");
    auto child=ui.mount("modal",[](Graph& graph,Column& view) {
        return graph.expose(view.textField("other","Other","B").value);
    });
    ui.record();
    auto view=ui.update(300,200);
    auto first=view.rows[0].id, second=view.rows[1].id;
    CHECK(ui.focus(first));
    CHECK(ui.editText({EditKind::Compose,"private"}));
    const auto& row=ui.update(300,200).rows[0];
    CHECK(AccessibleText(row).value=="A" && row.editor->preedit=="private");
    CHECK(!selectAccessibleText(ui,first,0,1));
    CHECK(!setAccessibleText(ui,first,"override"));
    CHECK(!ui.pending() && !ui.focusedField()->editor->preedit.empty());
    ui.pushFocus(child.scope);
    CHECK(!setAccessibleText(ui,first,"blocked"));
    CHECK(setAccessibleText(ui,second,"private"));
    ui.update(300,200);
    CHECK(g.read(child.ports)=="private" && g.read(primary.value)=="A");
    CHECK(g.stopRecording().find("private")==std::string::npos);
    ui.edit([&]{g.unmount(child.scope);});
    CHECK(!setAccessibleText(ui,second,"stale"));
    ui.update(0,200);
    CHECK(!setAccessibleText(ui,first,"hidden"));
    CHECK(ui.update(300,200).rows[0].text=="A");
}
}

int main() try {
    offsets();
    changedRanges();
    editAndReplay();
    isolation();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
