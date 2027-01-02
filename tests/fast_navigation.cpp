#include <tessel/fast.hpp>
#include <algorithm>
#include <fstream>
#include <iostream>

using namespace tessel;
using namespace tessel::fast;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(std::to_string(__LINE__)+": "+#expr); } while (false)
namespace {
template<class F> void reject(F action) {
    try { action(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("expected rejection");
}
struct Window {
    Scene scene;
    Column& ui;
    int width=850,height=570;
    explicit Window(const std::string& src):scene(src),ui(scene.column()) {}
    void frame() { ui.update(width,height); }
    void size(int w,int h) { width=w; height=h; frame(); }
    const RowSnapshot& row(std::string_view key) const {
        auto& rows=ui.snapshot().rows;
        auto it=std::ranges::find(rows,key,&RowSnapshot::key);
        if (it==rows.end()) throw std::runtime_error("missing row "+std::string(key));
        return *it;
    }
    void focused(std::string_view key) const {
        CHECK(row(key).focused && row(key).canFocus());
        CHECK(std::ranges::count(ui.snapshot().rows,true,&RowSnapshot::focused)==1);
    }
    void key(InputKind k,bool shift=false) { ui.route({k,0,0,shift}); frame(); }
    void tap(std::string_view key) {
        auto r=row(key).bounds;
        CHECK(r.w && r.h);
        float x=r.x+r.w/2,y=r.y+r.h/2;
        ui.route({InputKind::Down,x,y});
        ui.route({InputKind::Up,x,y});
        frame();
    }
    void click(const std::string& key) { CHECK(ui.invoke(key)); frame(); }
};
void layers(const std::string& source) {
    using enum InputKind;
    Window w(source);
    auto& s=w.scene;
    auto& ui=w.ui;
    auto launches=s.graph().counter("launches");
    s.graph().wire(s.event("Launch"),launches.inc);
    w.frame();
    CHECK(ui.invoke("identity") && !ui.focus(w.row("launch").id));
    s.graph().discardInputs();
    w.frame();
    CHECK(s.activeLayer().empty());
    CHECK(ui.invoke("identity") && !ui.invoke("launch"));
    w.frame();
    CHECK(s.activeLayer()=="accountMenu");
    w.focused("changeUser");
    CHECK(!ui.invoke("home") && !ui.focus(w.row("launch").id));
    w.key(ArrowUp); w.focused("closeAccount");
    w.key(ArrowDown); w.focused("changeUser");
    w.key(ListEnd); w.focused("closeAccount");
    w.key(ListHome); w.focused("changeUser");
    w.key(Enter);
    w.focused("cancelSwitch");
    CHECK(s.activeLayer()=="switchPrompt" && !ui.invoke("closeAccount"));
    CHECK(std::ranges::count_if(ui.snapshot().rows,&RowSnapshot::canFocus)==2);
    w.key(Tab,true); w.focused("confirmSwitch");
    w.key(Tab); w.focused("cancelSwitch");
    w.tap("launch");
    CHECK(s.activeLayer()=="switchPrompt" && !s.graph().read(launches.value));
    w.focused("cancelSwitch");
    w.key(Blur);
    CHECK(s.activeLayer()=="switchPrompt");
    w.key(Tab); w.focused("cancelSwitch");
    for (auto [a,b]:{std::pair{320,420},{420,810},{900,570},{1440,900},{208,150}}) {
        w.size(a,b);
        w.focused("cancelSwitch");
        for (auto id:{"switchPrompt","accountMenu","cancelSwitch","confirmSwitch","changeUser"}) {
            auto r=w.row(id).bounds;
            CHECK(r.w>0 && r.h>0 && r.x>=0 && r.y>=0 && r.x+r.w<=a+.001f && r.y+r.h<=b+.001f);
        }
        CHECK(!ui.invoke("launch"));
    }
    w.size(850,570);
    auto r=w.row("confirmSwitch").bounds;
    ui.route({Down,r.x+10,r.y+10});
    CHECK(ui.captured());
    w.key(Cancel); // cancel the pointer press first
    CHECK(!ui.captured() && s.activeLayer()=="switchPrompt");
    ui.route({Up,r.x+10,r.y+10});
    w.key(Cancel);
    CHECK(s.activeLayer()=="accountMenu");
    w.focused("changeUser");
    w.tap("launch"); // outside closes only the menu
    CHECK(s.activeLayer().empty() && !s.graph().read(launches.value));
    w.focused("identity");
    w.click("identity");
    w.key(Blur);
    CHECK(s.activeLayer().empty());
    w.click("identity"); w.click("changeUser"); w.click("confirmSwitch");
    w.focused("identity");
    CHECK(s.activeLayer().empty() && w.row("identity").name=="本地用户");
    CHECK(w.row("notification").text=="已切换本地用户");
    w.click("identity"); w.click("userSettings");
    CHECK(s.activeLayer().empty() && s.page()=="Settings");
    w.focused("preferences");
}
void history(const std::string& source) {
    Window w(source);
    auto& s=w.scene;
    w.frame();
    CHECK(s.page()=="Home" && !w.ui.invoke("goBack") && !w.ui.invoke("goForward"));
    w.click("library"); w.click("library");
    CHECK(w.ui.focusSearch() && w.ui.editText({EditKind::Insert,"工坊"}));
    w.frame(); w.click("store");
    w.key(InputKind::Back); w.focused("library");
    CHECK(s.page()=="Library" && w.row("search").text=="工坊");
    w.click("goBack"); CHECK(s.page()=="Home" && !w.ui.invoke("goBack"));
    w.click("goForward"); CHECK(s.page()=="Library");
    w.click("preferences"); CHECK(!w.ui.invoke("goForward"));
    w.click("identity"); w.key(InputKind::Back);
    CHECK(s.activeLayer().empty() && s.page()=="Settings");
    s.back(); w.frame();
    s.forward(); w.frame(); CHECK(s.page()=="Settings");
    s.navigate("Resources"); w.frame(); w.focused("store");
    reject([&]{ s.navigate("unknown"); });
    for (int i=0;i<70;++i) s.navigate(i%2?"Home":"Library");
    w.frame();
    for (int i=0;i<63;++i) s.back();
    w.frame(); CHECK(!w.ui.invoke("goBack"));
}
void notices(const std::string& source) {
    Window w(source);
    auto& s=w.scene;
    w.frame();
    CHECK(s.advanceTime(0)==-1 && s.notifications().empty());
    s.notify("A"); s.notify("B"); w.frame();
    CHECK(s.notifications().front().text=="B" && w.row("notification").text=="A");
    CHECK(!s.sample(10,true).animating && s.nextFrameDelay()==-1);
    // Restoring motion does not restart A. The new toast B still springs in.
    CHECK(!s.sample(11).animating && s.nextFrameDelay()==-1);
    CHECK(s.advanceTime(30)==3200 && s.advanceTime(3229)==1);
    CHECK(w.ui.invoke("dismissNotice"));
    CHECK(s.advanceTime(3230)==0); // timer racing a manual dismiss
    w.frame();
    CHECK(w.row("notification").text=="B" && s.advanceTime(3230)==3200);
    CHECK(s.sample(3300).animating && s.nextFrameDelay()==0);
    CHECK(!s.sample(3800).animating && s.nextFrameDelay()==-1);
    CHECK(s.advanceTime(6430)==0); w.frame();
    CHECK(!w.ui.invoke("dismissNotice") && s.notifications().size()==2 && s.advanceTime(6430)==-1);
    CHECK(w.row("notices").selected==true);
    for (auto msg:{"C","D","E","F","G"}) s.notify(msg);
    w.frame();
    auto history=s.notifications();
    CHECK(history.size()==4 && history.back().text=="D" && w.row("notification").text=="D");
    w.click("notices");
    CHECK(w.row("msg0").text=="G" && w.row("msg3").text=="D" && w.row("unread").text=="4");
    w.tap("readInbox"); w.focused("closeInbox");
    CHECK(w.row("notices").selected==false && !s.notifications().front().unread);
    w.tap("clearInbox"); w.focused("closeInbox");
    CHECK(s.notifications().empty() && w.row("emptyInbox").bounds.h && !w.ui.invoke("clearInbox"));
    w.click("closeInbox"); w.focused("notices");
    w.click("preferences"); w.click("silent");
    s.notify("静音"); w.frame();
    CHECK(!w.row("notification").bounds.h && !w.ui.invoke("dismissNotice") && s.notifications().size()==1);
    reject([&]{s.notify("");});
    reject([&]{s.notify("a\nb");});
    reject([&]{s.notify(std::string(1025,'a'));});
    reject([&]{s.advanceTime(0);});
}
void dismissPresented(const std::string& source) {
    Window w(source);
    auto& s=w.scene;
    auto& ui=w.ui;
    ui.record(true);
    for (auto text:{"A","B","C","D"}) s.notify(text);
    w.size(420,810);
    CHECK(w.row("notification").text=="A" && s.advanceTime(0)==3200);
    // The timer is already queued, but the user can still see A.
    CHECK(s.advanceTime(3200)==0 && ui.invoke("dismissNotice"));
    w.frame();
    CHECK(w.row("notification").text=="B" && s.advanceTime(3200)==3200);
    CHECK(ui.invoke("dismissNotice") && ui.invoke(w.row("dismissNotice").id));
    w.frame();
    CHECK(w.row("notification").text=="C" && s.advanceTime(3300)==3200);
    auto r=w.row("dismissNotice").bounds;
    float x=r.x+r.w/2,y=r.y+r.h/2;
    ui.route({InputKind::Down,x,y});
    w.frame();
    CHECK(ui.captured() && s.advanceTime(6500)==0);
    w.frame();
    CHECK(!ui.captured() && !w.row("dismissNotice").pressed);
    ui.route({InputKind::Up,x,y});
    w.frame();
    CHECK(w.row("notification").text=="D" && s.notifications().size()==4);
    w.focused("dismissNotice");
    w.key(InputKind::Enter);
    CHECK(!w.row("dismissNotice").canInvoke() && s.notifications().size()==4);
    Window copy(source);
    copy.ui.replay(s.graph().stopRecording());
    CHECK(s.notifications()==copy.scene.notifications());
    CHECK(svg(s.sample(7000,true))==svg(copy.scene.sample(7000,true)));
}

void dismissQueue() {
    Window w(R"(view Notices(450,200) {
        notifications n(2,100);
        Button close=new(0,0,125,50){Text="Close"};
        Button clear=new(135,0,125,50){Text="Clear"};
        Button post=new(270,0,125,50){Text="Post"};
        Toast message=new(0,60,400,40){Text=n.Message,Visible=n.Showing};
        wire close.Click=>n.Dismiss();
        wire clear.Click=>n.Clear();
        wire post.Click=>n.Post("new");
    })");
    auto& ui=w.ui;
    auto& s=w.scene;
    w.frame();
    // No toast was visible, so closing cannot consume a concurrent post.
    CHECK(ui.invoke("post") && ui.invoke("close")); w.frame();
    CHECK(w.row("message").text=="new");
    s.notify("B"); w.frame();
    s.notify("C"); // full queue, evicts the visible toast
    CHECK(ui.invoke("close")); w.frame();
    CHECK(w.row("message").text=="B" && s.notifications().size()==2);
    CHECK(ui.invoke("clear") && ui.invoke("post") && ui.invoke("close")); w.frame();
    CHECK(w.row("message").text=="new" && s.notifications().size()==1);
    s.notify("new"); w.frame();
    CHECK(s.advanceTime(0)==100 && s.advanceTime(100)==0);
    s.graph().tick(); // newer committed state, identical label, old snapshot
    CHECK(ui.invoke("close")); w.frame();
    CHECK(w.row("message").text=="new" && s.advanceTime(100)==100);
    CHECK(ui.invoke("close"));
    s.graph().discardInputs(); w.frame();
    CHECK(w.row("message").text=="new" && !ui.pending());
    w.click("close");
    CHECK(!w.row("message").bounds.h && s.notifications().size()==2);
}

void dismissSources() {
    Window w(R"(view Controls(520,280) {
        source data;
        notifications n(4,0);
        SearchBox query=new(0,0,190,44){Text="Search"};
        ListView rows=new(0,60,190,160){Items=data,RowHeight=40};
        Button close=new(210,0,120,60){Text="Close",RequiresSelection=rows};
        Toast message=new(210,80,290,40){Text=n.Message,Visible=n.Showing};
        wire rows.Activate=>n.Dismiss();
        wire close.Click=>n.Dismiss();
        wire query.Submit=>n.Dismiss();
    })");
    auto& ui=w.ui;
    auto& s=w.scene;
    s.setItems("data",ListModel({{8,"Eight"},{9,"Nine"}}));
    for (auto text:{"A","B","C","D"}) s.notify(text);
    w.frame();
    CHECK(ui.invoke("rows/8") && ui.invoke("rows/9")); w.frame();
    CHECK(w.row("message").text=="B" && w.row("close").canInvoke());
    CHECK(ui.invoke("close") && ui.invoke("close")); w.frame();
    CHECK(w.row("message").text=="C");
    CHECK(ui.focus(w.row("query").id));
    ui.route({InputKind::Enter}); ui.route({InputKind::Enter}); w.frame();
    CHECK(w.row("message").text=="D");
    CHECK(ui.invoke("close"));
    s.setItems("data",ListModel({{8,"Eight"}})); w.frame();
    CHECK(w.row("message").text=="D" && !w.row("close").canInvoke());
}

void replay(const std::string& source) {
    Window a(source),b(source);
    a.ui.record(true);
    a.frame();
    a.click("library"); a.click("store"); a.key(InputKind::Back);
    a.click("identity"); a.key(InputKind::Enter);
    a.size(390,800); a.key(InputKind::Cancel); a.key(InputKind::Cancel);
    a.scene.notify("示例消息"); a.frame();
    CHECK(a.scene.advanceTime(0)==3200 && a.scene.advanceTime(3200)==0);
    a.frame(); a.click("notices"); a.click("readInbox");
    b.ui.replay(a.scene.graph().stopRecording());
    CHECK(a.scene.notifications()==b.scene.notifications());
    CHECK(b.scene.page()=="Library" && b.scene.activeLayer()=="notificationCenter");
    CHECK(svg(a.scene.sample(5000,true))==svg(b.scene.sample(5000,true)));
}
void minimal() {
    Window w(R"(view Simple(300,200) {
        navigator history = [List, Edit, More];
        notifications center(2,0);
        Button start=new(0,140,100,50){Text="Open"};
        Button go=new(120,0,100,50){Text="Replace"};
        Button reset=new(120,60,100,50){Text="Reset"};
        menu menuA("Tools",start,170,94) {
            MenuItem create=new(10,10,150,32){Text="Create"};
            MenuItem cancel=new(10,52,150,32){Text="Cancel"};
        };
        dialog add("Create",220,160) {
            SearchBox query=new(10,10,200,48){Text="Name"};
            Button ok=new(10,90,140,50){Text="OK"};
        };
        wire start.Click=>menuA.Open();
        wire cancel.Click=>menuA.Close();
        wire create.Click=>add.Open();
        wire query.Submit=>add.Close();
        wire go.Click=>history.Replace(Edit);
        wire reset.Click=>history.Reset(More);
    })");
    w.size(300,200);
    w.click("start");
    auto panel=w.row("menuA").bounds;
    CHECK(panel.y+panel.h<w.row("start").bounds.y);
    w.key(InputKind::Enter); w.focused("query");
    CHECK(w.ui.editText({EditKind::Compose,"测试",1,0}));
    w.frame(); w.key(InputKind::Cancel);
    CHECK(w.scene.activeLayer()=="add");
    w.key(InputKind::Enter);
    CHECK(w.scene.activeLayer()=="menuA");
    w.key(InputKind::Cancel); w.click("go");
    w.scene.back(); w.frame(); CHECK(w.scene.page()=="Edit");
    w.scene.navigate("List"); w.frame(); w.click("reset");
    w.scene.back(); w.frame(); CHECK(w.scene.page()=="More");
    w.scene.notify("manual"); w.frame(); CHECK(w.scene.advanceTime(9000)==-1);
}
void malformed() {
    for (auto part:{
        "navigator p=[A,A];","navigator p=[A]; navigator q=[B];",
        "navigator p=[A]; wire b.Click=>p.Go(Z);",
        "navigator p=[A]; Text t=new(0,0,5,5){Visible=p==1};",
        "notifications n(0,1);","notifications n(3,70000);",
        R"(notifications n(1,0); wire b.Click=>n.Post("");)",
        "notifications n(1,0); Text t=new(0,0,5,5){Text=n.Item(1)};",
        R"(dialog d("D",50,50){Text t=new(1,1,20,20);};)",
        R"(menu m("M",missing,50,50){Button x=new(1,1,20,20){Text="x"};};)",
        R"(dialog d("D",50,50){Button x=new(1,1,60,20){Text="x"};};)",
        R"(dialog d("D",50,50){Button x=new(1,1,20,20){Text="x"};};wire b.Click=>d.Close();)",
        R"(navigator p=[A]; dialog d("D",50,50){Button x=new(1,1,20,20){Text="x"};};wire b.Click=>d.Open();wire b.Click=>p.Go(A);)",
        R"(dialog d("D",50,50){Button x=new(1,1,20,20){Text="x"};}; layout L(10,60,60){x=new(2,2,4,4);};)"})
        reject([&]{ Scene scene(std::string(R"(view Bad(100,100){ Button b=new(0,0,30,30){Text="ok"}; )")+part+"}"); });
}
}
int main(int argc,char** argv) try {
    CHECK(argc==2);
    std::ifstream file(argv[1],std::ios::binary);
    const std::string source{std::istreambuf_iterator<char>(file),{}};
    layers(source);
    history(source);
    notices(source);
    dismissPresented(source);
    dismissQueue();
    dismissSources();
    replay(source);
    minimal();
    malformed();
} catch (const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
