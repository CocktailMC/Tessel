#include <tessel/fast.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iostream>
#include <thread>

using namespace tessel;
using namespace tessel::fast;
using namespace std::chrono_literals;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(std::to_string(__LINE__)+": "+#expr); } while (false)

namespace {
constexpr auto demo=R"(view Browser(500,320) {
    source data;
    SearchBox query=new(0,0,240,40){Text="Search"};
    ListView list=new(0,50,240,160){Items=data, Search=query, RowHeight=40};
    Text name=new(0,220,220,40){Text=list.Selected, Visible=list.HasSelection};
    Text count=new(0,270,220,40){Text=list.Count};
    ListView other=new(260,50,240,160){Items=data,RowHeight=40};
    Button retry=new(260,0,110,40){Text="Retry"};
    Button stop=new(380,0,110,40){Text="Cancel",Visible=data.Loading};
    Button open=new(260,220,110,40){Text="Open"};
    Text error=new(260,270,210,40){Text="Error",Visible=data.Failed};
    dialog modal("Block",300,160) {
        Button close=new(10,90,180,40){Text="Close"};
    };
    event Pick;
    wire list.Activate=>Pick;
    wire retry.Click=>data.Reload();
    wire stop.Click=>data.Cancel();
    wire open.Click=>modal.Open();
    wire close.Click=>modal.Close();
})";

template<class F> void reject(F action) {
    try { action(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("expected rejection");
}
template<class F> void until(F ready) {
    auto limit=std::chrono::steady_clock::now()+10s;
    while (!ready()) {
        if (std::chrono::steady_clock::now()>limit) throw std::runtime_error("worker stalled");
        std::this_thread::sleep_for(1ms);
    }
}
struct App {
    Scene s;
    Column& ui;
    Graph& g;
    explicit App(std::string_view code=demo):s(code),ui(s.column()),g(s.graph()) {}
    void frame(int w=500,int h=320) {ui.update(w,h);}
    void drain() {
        until([&]{ if (g.pending()) frame(); return !g.runningTasks() && !g.pending(); });
    }
    const RowSnapshot& row(std::string_view name) const {
        auto& rows=ui.snapshot().rows;
        auto r=std::ranges::find(rows,name,&RowSnapshot::key);
        if (r==rows.end()) throw std::runtime_error("missing "+std::string(name));
        return *r;
    }
    auto value(std::string_view key) const {return g.read(s.state(key));}
    void click(std::string key) {CHECK(ui.invoke(key)); frame();}
    void search(std::string text) {
        CHECK(ui.focusSearch());
        CHECK(ui.editText({text.empty()?EditKind::Backspace:EditKind::Insert,std::move(text)}));
        frame();
    }
    void scroll(int lines) {ui.route({InputKind::Scroll,50,132,false,false,lines}); frame();}
};

ListModel numbers(int n) {
    std::vector<ListItem> data;
    for (int i=1;i<=n;++i) data.push_back({std::uint32_t(i),"row "+std::to_string(i)});
    return ListModel(std::move(data));
}

void scale() {
    App a;
    auto count=a.g.counter("clicks");
    a.g.wire(a.s.event("Pick"),count.inc);
    auto last=a.g.fold<std::int64_t>("last",std::int64_t{-1},[](auto,auto id){return id;});
    a.g.wire(a.s.activated("list"),last.in);
    a.frame();
    CHECK(a.value("data.Unbound") && a.value("list.Empty") && !a.value("list.HasSelection"));
    auto initial=a.g.stats();
    auto passes=a.ui.stats().layoutPasses;
    auto size=a.ui.snapshot().rows.size();
    auto before=a.s.sample(0,true);
    a.s.setItems("data",numbers(100000));
    CHECK(a.value("data.Unbound"));
    a.frame();
    CHECK(a.value("data.Ready") && a.value("data.Bound") && a.value("list.Count")==100000);
    CHECK(a.ui.snapshot().rows.size()==size+8 && a.ui.stats().generated==8);
    CHECK(a.g.stats().nodes==initial.nodes && a.g.stats().wires==initial.wires);
    CHECK(a.row("count").text=="100000" && a.row("list/1").position->count==100000);
    CHECK(!a.ui.invoke("list/100000"));
    auto shot=a.s.sample(0,true);
    CHECK(shot.commands.size()<before.commands.size()+40);
    CHECK(svg(shot).find("row 99999")==std::string::npos);
    a.scroll(1);
    CHECK(a.ui.stats().generated==1 && a.row("list/2").position->index==1);
    a.scroll(INT32_MAX);
    CHECK(a.value("list.First")==99996 && a.value("other.First")==0);
    CHECK(a.row("list/100000").position->index==99999);
    CHECK(a.ui.stats().layoutPasses==passes && a.g.stats().planBuilds==initial.planBuilds);
    a.click("list/100000");
    CHECK(a.g.read(last.value)==100000 && a.g.read(count.value)==1);
    CHECK(a.value("list.Key")==100000 && a.value("other.Key")==-1);
    CHECK(*a.row("list/100000").selected && a.row("name").text=="row 100000");
    a.scroll(INT32_MIN);
    CHECK(a.value("list.First")==0 && !a.ui.invoke("list/100000"));
    a.search("nothing");
    CHECK(a.value("list.Empty") && a.value("list.Key")==100000 && a.value("other.Count")==100000);
    CHECK(a.ui.snapshot().rows.size()==size+4);
    CHECK(svg(a.s.sample(1,true)).find("row 100000")!=std::string::npos);
    a.search("row 99999");
    CHECK(a.value("list.Count")==1 && a.value("list.First")==0);
    a.ui.route({InputKind::ArrowDown}); a.frame();
    CHECK(a.row("list/99999").focused && !*a.row("list/99999").selected);
    a.ui.route({InputKind::Enter}); a.frame();
    CHECK(a.value("list.Key")==99999 && a.g.read(count.value)==2);
    a.search("");
    a.ui.route({InputKind::ArrowDown}); a.frame();
    a.ui.route({InputKind::ListEnd}); a.frame();
    CHECK(a.row("list/100000").focused && a.value("list.Key")==99999);
    a.frame(1000,640);
    CHECK(a.row("list/99993").position->index==99992);
    a.ui.route({InputKind::Scroll,50,132,false,false,-1});
    a.ui.route({InputKind::Scroll,50,132,false,false,-1});
    a.frame();
    CHECK(a.row("list/99991").position->index==99990);
    a.click("open");
    CHECK(!a.ui.invoke("list/99992") && a.row("close").focused);
    auto first=a.value("list.First");
    a.scroll(123);
    CHECK(a.value("list.First")==first && !a.ui.focusSearch());
    a.click("close");
    CHECK(a.s.activeLayer().empty());
    CHECK(svg(shot).find("row 1")!=std::string::npos);
}

void longLabels(const std::string& lemon) {
    const std::string head="森林-",tail="-42.jar";
    auto name=head+std::string(4096-head.size()-tail.size(),'W')+tail;
    name.replace(1800,6,"雪原");
    App a(lemon);
    auto frame=[&]{a.frame(850,570);};
    a.s.setItems("catalog",ListModel({{7,name},{8,"普通"}}));
    a.s.navigate("Library"); frame();
    auto checkPicture=[&] {
        auto preview=svg(a.s.sample(0,true));
        CHECK(preview.find(name)==std::string::npos && preview.find(head)!=std::string::npos);
        CHECK(preview.find("…")!=std::string::npos && preview.find(tail)!=std::string::npos);
        int measured=0;
        auto picture=a.s.sampleMeasured(0,true,[&](int,char32_t,char32_t){
            ++measured;
            return 12;
        });
        auto item=std::ranges::find_if(picture.commands,[&](const Command& cmd){
            return cmd.text.starts_with(head);
        });
        CHECK(item!=picture.commands.end() && item->text.ends_with(tail));
        CHECK(item->text.find("…")!=std::string::npos && item->text.size()<60);
        CHECK(measured>0 && measured<300);
    };
    checkPicture();
    CHECK(a.ui.focusSearch() && a.ui.editText({EditKind::Insert,"雪原"}));
    frame();
    CHECK(a.value("instances.Count")==1 && a.row("instances/7").name==name);
    a.ui.route({InputKind::ArrowDown}); frame();
    struct Clipboard : TextClipboard {
        std::string value;
        std::string readText() override {return value;}
        bool writeText(const std::string& text) override {value=text; return true;}
    } clipboard;
    CHECK(a.ui.clipboard(ClipboardAction::Copy,clipboard) && clipboard.value==name);
    a.ui.route({InputKind::Enter}); frame();
    CHECK(a.s.page()=="Home" && a.row("chosen").name==name);
    CHECK(a.g.read(a.s.text("instances.Selected"))==name && a.value("instances.Key")==7);
    checkPicture();
    a.s.back(); frame();
    CHECK(*a.row("instances/7").selected);
    a.s.setItems("catalog",ListModel({{7,"短名"}})); frame();
    CHECK(a.ui.focusSearch() && a.ui.editText({EditKind::Backspace}));
    frame();
    CHECK(svg(a.s.sample(1,true)).find("短名")!=std::string::npos);
    // Do not submit an empty caption to the native text rasterizer when
    // even a single ellipsis exceeds the available width.
    App tiny("view A(5,40){source data; ListView rows=new(0,0,5,40){Items=data};}");
    tiny.s.setItems("data",ListModel({{1,name}})); tiny.frame(5,40);
    auto picture=tiny.s.sampleMeasured(0,true,[](int,char32_t,char32_t){return 14;});
    CHECK(std::ranges::none_of(picture.commands,[](const Command& cmd){return cmd.kind==Command::Kind::Text;}));
}

void updates() {
    App a;
    a.s.setItems("data",ListModel({{UINT32_MAX,"<&>"},{0,"Zero"},{2,"Two"}}));
    a.frame();
    CHECK(svg(a.s.sample(0,true)).find("&lt;&amp;&gt;")!=std::string::npos);
    auto id=a.row("list/0").id;
    a.click("list/0"); a.click("other/4294967295");
    CHECK(a.value("list.Key")==0 && a.value("other.Key")==UINT32_MAX);
    a.s.setItems("data",ListModel({{2,"Two"},{UINT32_MAX,"High"},{0,"Changed"}}));
    a.frame();
    CHECK(a.row("list/0").id==id && a.row("name").text=="Changed" && *a.row("list/0").selected);
    CHECK(a.g.read(a.s.text("other.Selected"))=="High");
    a.ui.route({InputKind::Down,70,148});
    CHECK(a.ui.captured());
    a.s.setItems("data",ListModel({{2,"Two"}})); a.frame();
    CHECK(!a.ui.captured() && a.value("list.NoSelection") && a.value("other.NoSelection"));
    a.s.setItems("data",ListModel({{0,"Back"}})); a.frame();
    CHECK(a.value("list.Key")==-1 && a.row("name").bounds.h==0);
    reject([&]{a.s.setItems("data",ListModel({{1,"invalid\ntext"}}));});
    reject([&]{a.s.setItems("data",ListModel({{1,std::string(4097,'a')}}));});
    reject([&]{a.s.setItems("data",ListModel({{1,"a"},{1,"b"}}));});
    reject([&]{a.s.loadAsync("data",{});});
    CHECK(a.g.read(a.s.items("data")).at(0).label=="Back");
    a.s.setItems("data",{}); a.frame();
    CHECK(a.value("data.Bound") && a.value("data.Ready") && a.value("list.Empty"));
    CHECK(!a.ui.invoke("list/0"));
}

void refreshActivation() {
    App a;
    auto picks=a.g.counter("picks");
    a.g.wire(a.s.event("Pick"),picks.inc);
    auto keys=a.g.fold<std::int64_t>("keys",std::string{},[](auto log,auto key){
        return log+std::to_string(key)+" ";
    });
    a.g.wire(a.s.activated("list"),keys.in);
    a.s.setItems("data",numbers(4)); a.frame();
    a.click("list/1");
    // A pending replacement removes the focused row. Do not forward its
    // stale key, select its neighbour or clear a different valid selection.
    CHECK(a.ui.focus(a.row("list/2").id));
    a.s.setItems("data",ListModel({{1,"One"},{3,"Three"}}));
    a.ui.route({InputKind::Enter}); a.frame();
    CHECK(a.g.read(picks.value)==1 && a.g.read(keys.value)=="1 ");
    CHECK(a.value("list.Key")==1 && a.row("name").text=="One");
    CHECK(!a.row("list/3").focused && !*a.row("list/3").selected);
    // An accessible invocation and a pointer release can precede the
    // refresh too. Surviving keys keep their order, even on repeated picks.
    CHECK(a.ui.invoke("list/3") && a.ui.invoke("list/3"));
    a.ui.route({InputKind::Down,10,60});
    a.ui.route({InputKind::Up,10,60});
    a.s.setItems("data",ListModel({{4,"Four"},{3,"Renamed"}})); a.frame();
    CHECK(a.g.read(picks.value)==3 && a.g.read(keys.value)=="1 3 3 ");
    CHECK(a.value("list.Key")==3 && a.row("name").text=="Renamed");
    CHECK(a.ui.invoke("list/3"));
    a.s.setItems("data",ListModel({{3,"Moved"},{4,"Four"}})); a.frame();
    CHECK(a.g.read(picks.value)==4 && a.row("name").text=="Moved");
}

void sparseActivation() {
    App a;
    a.ui.record(true);
    ListModel all({{11,"skip"},{0,"pick zero"},{12,"skip"},{99,"other"},{UINT32_MAX,"pick high"}});
    auto subset=all.filter([](const ListItem& item){return item.label!="skip";});
    a.s.setItems("data",subset); a.frame();
    a.search("pick");
    CHECK(a.value("list.Count")==2 && a.value("other.Count")==3);
    a.click("list/4294967295");
    CHECK(a.value("list.Key")==UINT32_MAX && a.row("name").text=="pick high");
    // Same backing vector, new source membership. The stale hint still
    // points at the right key, but that key has left the source.
    CHECK(a.ui.invoke("list/4294967295"));
    a.s.setItems("data",all.filter([](const ListItem& row){return row.key!=UINT32_MAX;}));
    a.frame();
    CHECK(a.value("list.NoSelection"));
    CHECK(a.ui.invoke("list/0") && a.ui.invoke("other/11"));
    a.s.setItems("data",ListModel({{0,"pick renamed"},{11,"moved"}})); a.frame();
    CHECK(a.value("list.Key")==0 && a.row("name").text=="pick renamed");
    CHECK(a.value("other.Key")==11 && a.g.read(a.s.text("other.Selected"))=="moved");
    // Recording contains only the supplied rows, not the backing offsets.
    App replay;
    replay.ui.replay(a.g.stopRecording());
    CHECK(replay.value("list.Key")==0 && replay.value("other.Key")==11);
    CHECK(svg(replay.s.sample(0,true))==svg(a.s.sample(0,true)));
}

void sparseRetry() {
    App a;
    bool fail=true;
    auto keys=a.g.fold<std::int64_t>("log",std::string{},[&](auto log,auto key) {
        if (fail && key==0) throw std::overflow_error("retry");
        return log+std::to_string(key)+" ";
    });
    a.g.wire(a.s.activated("list"),keys.in);
    a.s.setItems("data",ListModel({{UINT32_MAX,"first"},{51,"second"},{0,"third"}}));
    a.frame();
    // Overflow the bounded hints without dropping or coalescing events.
    CHECK(a.ui.invoke("list/4294967295"));
    for (int i=0;i<9;++i) CHECK(a.ui.invoke("list/51"));
    CHECK(a.ui.invoke("list/0"));
    auto before=a.g.frame();
    try { a.frame(); } catch (const std::overflow_error&) { fail=false; }
    CHECK(!fail && a.g.frame()==before && a.g.pending());
    CHECK(a.g.read(keys.value).empty() && a.value("list.NoSelection"));
    // Retry the entire batch against a replacement with no key 51.
    a.s.setItems("data",ListModel({{0,"new"},{UINT32_MAX,"moved"}})); a.frame();
    CHECK(a.g.read(keys.value)=="4294967295 0 ");
    CHECK(a.value("list.Key")==0 && a.row("name").text=="new");
}

void activationOrder() {
    App a(R"(view Test(500,320) {
        source data;
        event ButtonEvent;
        event ListEvent;
        int last=0;
        theme Light { Ink=#111111 };
        theme Dark { Ink=#eeeeee };
        notifications inbox(4,3000);
        ListView rows=new(0,0,150,100){Items=data,RowHeight=40};
        Button button=new(180,0,100,40){Text="Button"};
        wire rows.Activate=>last.Set(1);
        wire button.Click=>last.Set(2);
        wire rows.Activate=>Theme.Set(Dark);
        wire rows.Activate=>inbox.Post("row");
        wire rows.Activate=>ListEvent;
        wire button.Click=>ButtonEvent;
    })");
    auto button=a.g.filterMap<Unit,std::string>("buttonEvent",[](Unit){return "B";});
    auto list=a.g.filterMap<Unit,std::string>("listEvent",[](Unit){return "L";});
    auto actions=a.g.merge<std::string>("actions");
    auto log=a.g.fold<std::string>("log",std::string{},std::plus<std::string>{});
    a.g.wire(a.s.event("ButtonEvent"),button.in,Policy::Immediate);
    a.g.wire(a.s.event("ListEvent"),list.in,Policy::Immediate);
    a.g.wire(button.out,actions.left,Policy::Immediate);
    a.g.wire(list.out,actions.right,Policy::Immediate);
    a.g.wire(actions.out,log.in,Policy::Immediate);
    a.s.setItems("data",numbers(2)); a.frame();
    CHECK(a.ui.invoke("rows/1") && a.ui.invoke("button"));
    a.s.setTheme("Light"); a.s.notify("host"); a.frame();
    CHECK(a.value("last")==2 && a.g.read(log.value)=="LB");
    CHECK(a.s.theme()=="Light" && a.s.notifications().size()==2 && a.s.notifications().front().text=="host");
    a.s.setTheme("Light"); a.s.notify("host");
    CHECK(a.ui.invoke("button") && a.ui.invoke("rows/1")); a.frame();
    CHECK(a.value("last")==1 && a.g.read(log.value)=="LBBL");
    CHECK(a.s.theme()=="Dark" && a.s.notifications().size()==4 && a.s.notifications().front().text=="row");
}

void selectionButtons() {
    App a(R"(view Guard(500,320) {
        source data;
        ListView rows=new(0,0,190,160){Items=data,RowHeight=40};
        Button run=new(220,0,120,60){Text=rows.Selected,RequiresSelection=rows};
        Button copy=new(220,80,120,60){Text="Copy",RequiresSelection=rows};
        event Run;
        wire run.Click=>Run;
    })");
    auto count=a.g.counter("count");
    a.g.wire(a.s.event("Run"),count.inc);
    auto log=a.g.fold<std::int64_t>("log",std::string{},[](auto text,auto key){
        return text+std::to_string(key)+" ";
    });
    a.g.wire(a.s.selectionClick("run"),log.in);
    auto copy=a.g.fold<std::int64_t>("copied",std::int64_t{-1},[](auto,auto key){return key;});
    a.g.wire(a.s.selectionClick("copy"),copy.in);
    auto rows=ListModel({{0,"zero"},{UINT32_MAX,"high"}});
    a.s.setItems("data",rows); a.frame();
    CHECK(!a.row("run").canFocus() && !a.ui.invoke("copy"));
    a.click("rows/0");
    CHECK(a.row("run").name=="zero" && a.ui.invoke("run") && a.ui.invoke("copy"));
    CHECK(a.ui.invoke("rows/4294967295") && a.ui.invoke("run"));
    a.frame();
    // The first click still carries zero. The second cannot switch to a
    // different selection that was not visible when it was routed.
    CHECK(a.g.read(copy.value)==0 && a.g.read(count.value)==1 && a.g.read(log.value)=="0 ");
    CHECK(a.value("rows.Key")==UINT32_MAX);
    // A graph-only tick can be ahead of the published button.
    CHECK(a.ui.invoke("rows/0"));
    a.g.tick();
    CHECK(a.value("rows.Key")==0 && a.row("run").name=="high");
    a.click("run");
    CHECK(a.g.read(count.value)==1 && a.row("run").name=="zero");
    a.ui.route({InputKind::Down,240,30});
    CHECK(a.ui.captured() && a.ui.invoke("rows/4294967295"));
    a.frame();
    CHECK(!a.ui.captured() && !a.row("run").pressed);
    a.ui.route({InputKind::Up,240,30}); a.frame();
    CHECK(a.g.read(count.value)==1);
    // Reordering and renaming leave the original target intact.
    a.ui.route({InputKind::Down,240,30});
    a.s.setItems("data",ListModel({{UINT32_MAX,"renamed"},{0,"zero"}})); a.frame();
    CHECK(a.ui.captured() && a.row("run").name=="renamed");
    a.ui.route({InputKind::Up,240,30}); a.frame();
    CHECK(a.g.read(count.value)==2 && a.g.read(log.value)=="0 4294967295 ");
    // Removing the selection and then restoring its key cannot resurrect it.
    CHECK(a.ui.invoke("run"));
    a.s.setItems("data",{}); a.s.setItems("data",rows); a.frame();
    CHECK(a.value("rows.NoSelection") && !a.ui.invoke("run") && a.g.read(count.value)==2);
}

void noticeCaptions() {
    constexpr auto code=R"(view Test(500,320){
        source data;
        notifications inbox(8,100);
        int profile=0;
        string[] names=["A","B"];
        ListView rows=new(0,0,180,160){Items=data,RowHeight=40};
        Button run=new(200,0,120,50){Text="Go",RequiresSelection=rows};
        Button swap=new(330,0,120,50){Text="Swap"};
        Button send=new(200,60,120,50){Text="Send"};
        Button plain=new(330,60,120,50){Text="Plain"};
        Toast toast=new(0,180,300,50){Text=inbox.Message};
        Text latest=new(0,240,240,50){Text=inbox.Item(0)};
        wire rows.Activate=>inbox.Post(rows.Selected);
        wire run.Click=>inbox.Post("go " + rows.Selected);
        wire send.Click=>inbox.Post(names[profile]);
        wire swap.Click=>profile.Next(2);
        wire plain.Click=>inbox.Post("plain");
    })";
    App a(code);
    a.ui.record(true);
    a.s.setItems("data",ListModel({{0,"zero"},{UINT32_MAX,"high"},{51,""}}));
    a.frame();
    CHECK(a.ui.invoke("rows/0"));
    a.s.notify("host");
    CHECK(a.ui.invoke("rows/4294967295") && a.ui.invoke("plain"));
    a.frame();
    auto history=a.s.notifications();
    CHECK(history.size()==4 && history[0].text=="plain" && history[1].text=="high");
    CHECK(history[2].text=="host" && history[3].text=="zero");
    CHECK(a.row("toast").name=="zero" && a.row("latest").name=="plain");
    CHECK(a.s.advanceTime(0)==100 && a.s.advanceTime(100)==0);
    a.frame();
    CHECK(a.row("toast").name=="host");
    CHECK(a.ui.invoke("run") && a.ui.invoke("rows/0"));
    a.frame();
    history=a.s.notifications();
    CHECK(history[0].text=="zero" && history[1].text=="go high");
    CHECK(a.ui.invoke("swap") && a.ui.invoke("send"));
    a.frame();
    CHECK(a.value("profile")==1 && a.row("latest").name=="A");
    a.click("send");
    CHECK(a.row("latest").name=="B");
    a.click("rows/51");
    CHECK(a.row("latest").name=="—" && a.s.notifications().size()==8);
    App replay(code);
    replay.ui.replay(a.g.stopRecording());
    CHECK(replay.s.notifications()==a.s.notifications());

    std::string label="首";
    for (int i=0;i<500;++i) label+="🍋雪";
    label+="尾42";
    a.s.setItems("data",ListModel({{7,label},{8,std::string(1024,'a')}}));
    a.frame();
    a.click("rows/8");
    CHECK(a.row("latest").name==std::string(1024,'a'));
    a.click("rows/7");
    a.click("run");
    auto message=a.s.notifications().front().text;
    CHECK(message.starts_with("go 首") && message.ends_with("尾42") && message.size()<=1024);
    CHECK(message.find("…")!=std::string::npos && a.row("latest").name==message);
    auto picture=a.s.sampleMeasured(0,true,[](int,char32_t,char32_t){return 12;});
    auto cmd=std::ranges::find_if(picture.commands,[](const Command& cmd){return cmd.text.starts_with("go 首");});
    CHECK(cmd!=picture.commands.end() && cmd->text.size()<80 && cmd->text.ends_with("尾42"));
    a.s.notify(message); // validate both UTF-8 boundaries via the public API
    a.frame();
}

void noticeValidation() {
    const std::string start=R"(view Test(500,320){
        source data;
        notifications inbox(8,100);
        int profile=0;
        string[] names=["A","B"];
        ListView rows=new(0,0,180,160){Items=data};
        ListView other=new(0,160,180,160){Items=data};
        Button run=new(200,0,120,50){Text="Go",RequiresSelection=rows};
        Button send=new(200,60,120,50){Text="Send"};
        wire )";
    for (auto wire:{"send.Click=>inbox.Post(rows.Selected)",
                    "run.Click=>inbox.Post(other.Selected)",
                    "rows.Activate=>inbox.Post(other.Selected)",
                    "rows.Activate=>inbox.Post(rows.Key)",
                    "run.Click=>inbox.Post(rows.Count)",
                    "send.Click=>inbox.Post(\"a\" + \"b\")",
                    "send.Click=>inbox.Post(unknown)",
                    "send.Click=>inbox.Post(names[profile]); wire run.Click=>profile.Set(2)"})
        reject([&]{ Scene s(start+wire+";}"); });
    const auto prefix=start+"rows.Activate=>inbox.Post(\"";
    const auto suffix="\" + rows.Selected);}";
    reject([&]{ Scene s(prefix+std::string(1014,'a')+suffix); });
    App a(prefix+std::string(1013,'a')+suffix);
    a.s.setItems("data",ListModel({{1,"🍋🍋🍋"}}));
    a.frame();
    a.click("rows/1");
    CHECK(a.s.notifications().front().text==std::string(1013,'a')+"🍋…🍋");
    Scene literal(prefix+std::string(1024,'a')+"\");}");
    // The immediate action path (no source) also samples the displayed page.
    App pages(R"(view Pages(500,320){
        navigator page=[Home,Next];
        notifications inbox(2,0);
        string[] titles=["Home","Next"];
        Button go=new(0,0,120,50){Text="Next"};
        wire go.Click=>page.Go(Next);
        wire go.Click=>inbox.Post("From " + titles[page]);
    })");
    pages.frame();
    pages.click("go");
    CHECK(pages.s.page()=="Next" && pages.s.notifications().front().text=="From Home");
    pages.click("go");
    CHECK(pages.s.notifications().front().text=="From Next");
}

void lemonLaunch(const std::string& code) {
    std::atomic<bool> release=false;
    auto monitor=[](App& app) {
        auto count=app.g.counter("launches");
        auto key=app.g.fold<std::int64_t>("launchedKey",std::int64_t{-1},[](auto,auto value){return value;});
        app.g.wire(app.s.event("Launch"),count.inc);
        app.g.wire(app.s.selectionClick("playLocal"),key.in);
        return std::pair{count.value,key.value};
    };
    App a(code);
    auto [count,key]=monitor(a);
    auto frame=[&]{a.frame(850,570);};
    a.ui.record(true);
    a.s.setItems("catalog",ListModel({{65537,"雪原"},{81,"山谷"}}));
    a.s.navigate("Library"); frame();
    CHECK(a.ui.invoke("instances/65537")); frame();
    CHECK(a.s.page()=="Home" && a.ui.focus(a.row("playLocal").id));
    a.s.loadAsync("catalog",[&](std::stop_token stop){
        while (!release && !stop.stop_requested()) std::this_thread::sleep_for(1ms);
        return ListModel({{81,"山谷"}});
    });
    frame();
    CHECK(a.value("catalog.Loading") && a.row("playLocal").focused);
    release=true;
    until([&]{return a.g.pending();});
    a.ui.route({InputKind::Enter}); frame();
    CHECK(a.value("instances.NoSelection") && a.value("catalog.Ready"));
    CHECK(!a.ui.invoke("playLocal") && !a.row("playLocal").focused);
    CHECK(!a.g.read(count) && a.g.read(key)==-1 && !a.value("requested") && a.s.notifications().empty());
    CHECK(a.ui.invoke("choose")); frame();
    CHECK(a.ui.invoke("instances/81")); frame();
    CHECK(a.ui.invoke("playLocal"));
    a.s.setItems("catalog",ListModel({{65537,"雪原"},{81,"新山谷"}})); frame();
    CHECK(a.row("chosen").name=="新山谷" && a.g.read(count)==1 && a.g.read(key)==81);
    CHECK(a.value("requested")==1 && a.s.notifications().size()==1);
    CHECK(a.s.notifications().front().text=="启动请求已发出 · 新山谷");
    // Reselecting the same instance or refreshing its label keeps its status.
    CHECK(a.ui.invoke("chosen")); frame();
    CHECK(a.ui.invoke("instances/81")); frame();
    a.s.setItems("catalog",ListModel({{81,"山谷 2"},{65537,"雪原"}})); frame();
    CHECK(a.row("ready").name=="请求已发" && a.value("requested")==1);
    CHECK(a.ui.invoke("chosen")); frame();
    CHECK(a.ui.focus(a.row("instances/65537").id));
    a.ui.route({InputKind::Enter}); frame();
    CHECK(a.row("chosen").name=="雪原" && a.value("requested")==0);
    CHECK(a.row("ready").name=="准备就绪" && a.row("readyNote").name=="READY TO PLAY");
    CHECK(a.s.notifications().size()==1 && a.g.read(count)==1);
    CHECK(a.ui.invoke("playLocal")); frame();
    CHECK(a.value("requested")==1 && a.g.read(key)==65537);
    a.s.loadAsync("catalog",[](std::stop_token){return ListModel({{81,"山谷"}});});
    until([&]{if (a.g.pending()) frame(); return !a.g.runningTasks() && !a.g.pending();});
    CHECK(a.value("instances.NoSelection") && a.row("choose").canFocus());
    CHECK(a.row("ready").name=="准备就绪" && !a.value("requested") && a.s.notifications().size()==2);
    auto history=a.s.notifications();
    CHECK(history[0].text=="启动请求已发出 · 雪原" && history[1].text=="启动请求已发出 · 新山谷");
    App replay(code);
    auto [calls,launched]=monitor(replay);
    replay.ui.replay(a.g.stopRecording());
    CHECK(replay.g.read(calls)==2 && replay.g.read(launched)==65537 && !replay.value("requested"));
    CHECK(replay.s.notifications()==a.s.notifications());
    CHECK(svg(replay.s.sample(0,true))==svg(a.s.sample(0,true)));
}

void demoStatus(const std::string& code) {
    App a(code);
    auto click=[&](const char* key){CHECK(a.ui.invoke(key)); a.frame(1440,900);};
    a.frame(1440,900);
    click("launch");
    click("alpine");
    CHECK(a.value("requested")==1);
    click("current");
    CHECK(!a.value("requested") && a.row("readyNote").text=="READY TO PLAY");
    click("launch");
    click("workshop");
    CHECK(!a.value("requested") && a.row("ready").text=="准备就绪");
    click("launch");
    // Binding a catalog replaces the demo even with no local selection.
    a.s.setItems("catalog",numbers(2)); a.frame(420,810);
    CHECK(a.value("catalog.Bound") && a.value("instances.NoSelection"));
    CHECK(!a.value("requested") && a.row("ready").name=="准备就绪");
    auto history=a.s.notifications();
    CHECK(history.size()==3 && history[0].text=="启动请求已发出 · 机械工坊");
    CHECK(history[1].text=="启动请求已发出 · 樱庭物语" && history[2].text=="启动请求已发出 · 高山生存");
}

void lemonRefresh(const std::string& code) {
    std::atomic<bool> release=false;
    App a(code);
    auto frame=[&]{a.frame(850,570);};
    a.ui.record(true);
    a.s.setItems("catalog",numbers(30));
    a.s.navigate("Library"); frame();
    CHECK(a.ui.focus(a.row("instances/1").id));
    a.s.loadAsync("catalog",[&](std::stop_token stop) {
        while (!release && !stop.stop_requested()) std::this_thread::sleep_for(1ms);
        return ListModel({{2,"雪原"},{4,"山谷"}});
    });
    frame();
    CHECK(a.value("catalog.Loading") && a.row("instances/1").focused);
    release=true;
    until([&]{return a.g.pending();});
    // A ready worker is collected after the already queued keyboard input.
    a.ui.route({InputKind::Enter}); frame();
    CHECK(a.s.page()=="Library" && a.value("instances.NoSelection"));
    CHECK(a.value("catalog.Ready") && !a.row("instances/2").focused);
    // End + Enter publishes the destination first. Remove that key between
    // publication and the follow-up tick that delivers the confirmation.
    a.s.setItems("catalog",numbers(30)); frame();
    CHECK(a.ui.focus(a.row("instances/1").id));
    a.ui.route({InputKind::ListEnd});
    a.ui.route({InputKind::Enter}); frame();
    CHECK(a.row("instances/30").focused && a.g.pending());
    a.s.setItems("catalog",numbers(29)); frame();
    CHECK(a.s.page()=="Library" && a.value("instances.NoSelection"));
    CHECK(a.ui.invoke("instances/2"));
    a.s.setItems("catalog",ListModel({{2,"雪原工坊"},{1,"山谷"}})); frame();
    CHECK(a.s.page()=="Home" && a.row("chosen").name=="雪原工坊");
    App replay(code);
    replay.ui.replay(a.g.stopRecording());
    CHECK(replay.s.page()=="Home" && replay.value("instances.Key")==2);
    CHECK(svg(a.s.sample(0,true))==svg(replay.s.sample(0,true)));
}

void searchBatch(const std::string& code) {
    using enum InputKind;
    std::atomic<bool> publish=false;
    App a(code);
    auto phone=[&]{a.frame(420,810);};
    auto query=[&](std::string text) {
        CHECK(a.ui.focusSearch() && a.ui.editText({EditKind::Insert,std::move(text)}));
        a.ui.route({ArrowDown});
    };
    a.ui.record(true);
    a.s.setItems("catalog",ListModel({{7,"雪山"},{3,"雪原"}}));
    a.s.navigate("Library"); a.frame(1440,900);
    a.s.loadAsync("catalog",[&](std::stop_token stop) {
        while (!publish && !stop.stop_requested()) std::this_thread::sleep_for(1ms);
        return ListModel({{9,"雪谷"},{3,"雪原"}});
    });
    a.frame(1440,900);
    CHECK(a.value("catalog.Loading") && !a.g.pending());
    publish=true;
    until([&]{return a.g.pending();});
    query("雪");
    a.ui.route({Enter});
    phone();
    CHECK(a.value("catalog.Ready") && a.row("instances/9").focused);
    // The entry was positional. An unseen replacement cannot inherit Enter.
    CHECK(!a.ui.pending() && a.value("instances.NoSelection") && a.s.page()=="Library");
    a.ui.route({Enter}); phone();
    CHECK(a.s.page()=="Home" && a.row("chosen").name=="雪谷");
    a.s.back(); a.s.setItems("catalog",numbers(40)); a.frame(1440,900);
    CHECK(a.value("instances.Empty"));
    // The query, navigation and confirmation all precede the next layout.
    query("row 1");
    a.ui.route({ArrowDown,0,0,false,true});
    a.ui.route({Enter}); phone();
    CHECK(a.row("instances/10").focused && a.ui.pending());
    phone();
    CHECK(a.s.page()=="Home" && a.row("chosen").name=="row 10");
    a.s.back(); a.frame(1440,900);
    query("row ");
    a.ui.route({PageDown}); a.ui.route({Enter}); phone();
    CHECK(a.ui.pending() && a.s.page()=="Library");
    phone();
    CHECK(a.row("instances/5").focused && a.ui.pending()); // four rows per page on Phone
    phone();
    CHECK(a.s.page()=="Home" && a.value("instances.Key")==5 && !a.ui.pending());
    App replay(code);
    replay.ui.replay(a.g.stopRecording());
    CHECK(replay.value("instances.Key")==5 && replay.s.page()=="Home");
    CHECK(svg(replay.s.sample(0,true))==svg(a.s.sample(0,true)));
}

void emptySearch() {
    App a;
    a.s.setItems("data",numbers(4)); a.frame();
    a.search("none");
    CHECK(a.value("list.Empty") && a.row("query").focused);
    a.ui.route({InputKind::ArrowDown});
    a.ui.route({InputKind::Enter}); a.frame();
    CHECK(a.row("query").focused && a.value("other.NoSelection"));
}

void workers() {
    std::atomic<bool> entered=false,stopped=false,release=false;
    std::atomic<int> attempt=0;
    App a;
    a.ui.record(true);
    a.s.setItems("data",numbers(2)); a.frame(); a.click("list/2");
    auto slow=[&](std::stop_token token) {
        entered=true;
        while (!token.stop_requested()) std::this_thread::sleep_for(1ms);
        stopped=true;
        return numbers(99);
    };
    a.s.loadAsync("data",slow); a.frame();
    until([&]{return entered.load();});
    CHECK(a.value("data.Loading") && a.row("stop").canInvoke());
    a.click("stop"); a.drain();
    CHECK(stopped && a.value("data.Cancelled") && a.value("list.Count")==2);
    entered=false;
    a.s.reload("data"); a.frame();
    until([&]{return entered.load();});
    a.s.loadAsync("data",[&](std::stop_token) {
        if (!attempt++) throw std::runtime_error("private diagnostic");
        return ListModel({{2,"reloaded"},{7,"new"}});
    });
    a.drain();
    CHECK(a.value("data.Failed") && a.row("error").bounds.h && a.value("list.Key")==2);
    CHECK(a.ui.inspect(true).find("private diagnostic")==std::string::npos);
    a.click("retry"); a.drain();
    CHECK(a.value("data.Ready") && a.row("name").text=="reloaded" && attempt==2);
    a.s.loadAsync("data",[&](std::stop_token token){
        while (!release && !token.stop_requested()) std::this_thread::sleep_for(1ms);
        return numbers(88);
    });
    a.frame(); release=true;
    until([&]{return a.g.pending();}); // finished, awaiting collection
    a.s.setItems("data",numbers(3)); a.drain();
    CHECK(a.value("list.Count")==3 && a.value("list.Key")==2);
    a.s.loadAsync("data",[](std::stop_token){return ListModel({{1,"bad\tdata"}});});
    a.drain();
    CHECK(a.value("data.Failed") && a.value("list.Count")==3);
    auto tape=a.g.stopRecording();
    App b;
    b.ui.replay(tape);
    CHECK(!b.g.runningTasks() && b.value("data.Failed") && b.value("list.Key")==2);
    CHECK(svg(a.s.sample(50,true))==svg(b.s.sample(50,true)));
    entered=false; stopped=false;
    {
        App transient;
        transient.s.loadAsync("data",slow);
        until([&]{return entered.load();});
    }
    CHECK(stopped);
}

void adjacent() {
    App a(R"(view Test(500,320) {
        source left;
        source right;
        ListView a=new(0,0,150,103){Items=left,RowHeight=40};
        ListView aa=new(180,0,150,103){Items=right,RowHeight=40};
        dialog info("Profile",260,150) {
            Text label=new(10,10,240,50){Text=aa.Selected};
            Button dismiss=new(10,80,160,45){Text="Close"};
        };
        wire aa.Activate=>info.Open();
        wire dismiss.Click=>info.Close();
    })");
    a.s.setItems("right",numbers(5)); a.frame();
    CHECK(a.ui.snapshot().rows.size()==5 && a.row("aa/1").bounds.x==180);
    CHECK(svg(a.s.sample(0,true)).find("row 2")!=std::string::npos);
    a.s.setItems("left",numbers(4)); a.frame();
    CHECK(a.ui.snapshot().rows.size()==7 && a.row("a/1").bounds.x==0);
    a.click("aa/2");
    CHECK(a.row("label").text=="row 2" && a.row("dismiss").focused);
    CHECK(svg(a.s.sample(0,true)).find("Close")!=std::string::npos);
    a.click("dismiss");
    CHECK(a.row("aa/2").focused && !a.row("a/2").focused);
    a.s.setItems("right",{}); a.frame();
    CHECK(a.value("aa.Empty") && a.value("a.Count")==4);
    CHECK(svg(a.s.sample(0,true)).find("row 1")!=std::string::npos);
}

void countConditions() {
    App a(R"(view Counts(500,320) {
        source data;
        SearchBox query=new(0,0,200,40){Text="Search"};
        ListView list=new(0,50,200,120){Items=data, Search=query};
        Button one=new(210,0,120,40){Text="One",Visible=data.Count != 0,Selected=list.Count == 1};
        Text total=new(210,60,120,40){Text=data.Count,Visible=data.Count == 20000 && list.Count != 0};
        Text maxRows=new(210,120,120,40){Text="Full",Visible=list.Count == 4294967296};
    })");
    a.frame();
    CHECK(!a.ui.invoke("one") && !a.row("maxRows").bounds.h);
    auto initial=a.g.stats();
    a.s.setItems("data",numbers(20000)); a.frame();
    CHECK(a.row("total").bounds.h && a.row("one").canFocus() && !*a.row("one").selected);
    a.search("row 20000");
    CHECK(*a.row("one").selected && a.row("total").name=="20000");
    a.search("missing");
    CHECK(!*a.row("one").selected && !a.row("total").bounds.h && a.row("one").canFocus());
    CHECK(a.g.stats().nodes==initial.nodes && a.g.stats().wires==initial.wires);
}

void catalogStates(const std::string& code) {
    App a(code);
    auto visible=[&](const char* key){return a.row(key).bounds.h>0;};
    auto check=[&](bool empty,bool unmatched) {
        CHECK(visible("emptyCatalog")==empty && visible("noMatches")==unmatched);
        CHECK(!visible("empty") && !a.ui.invoke("noMatches") && !a.ui.invoke("emptyCatalog"));
    };
    a.ui.record(true);
    a.s.navigate("Library");
    a.s.loadAsync("catalog",[](std::stop_token stop) {
        while (!stop.stop_requested()) std::this_thread::sleep_for(1ms);
        return numbers(1);
    });
    a.frame(618,1338);
    CHECK(visible("busy")); check(false,false);
    a.s.cancelLoad("catalog"); a.drain();
    CHECK(visible("stopped")); check(false,false);
    a.s.loadAsync("catalog",[](std::stop_token)->ListModel{throw std::runtime_error("failed");});
    a.drain();
    CHECK(visible("error")); check(false,false);
    a.s.loadAsync("catalog",[](std::stop_token){return ListModel{};});
    a.drain(); a.search("雪");
    CHECK(visible("refresh") && a.row("emptyCatalog").name=="清单为空，添加实例后请刷新");
    check(true,false);
    a.s.setItems("catalog",numbers(5)); a.frame(1338,618);
    a.ui.route({InputKind::ArrowDown}); a.frame(1338,618);
    CHECK(a.row("search").focused && a.value("catalog.Count")==5);
    check(false,true);
    a.s.setItems("catalog",ListModel({{8,"雪原"}})); a.frame(618,1338);
    CHECK(a.row("instances/8").canFocus() && a.row("search").focused);
    check(false,false);
    App replay(code);
    replay.ui.replay(a.g.stopRecording());
    CHECK(svg(a.s.sample(0,true))==svg(replay.s.sample(0,true)));
}

void language() {
    for (auto body:{
        "ListView l=new(0,0,80,80);",
        "ListView l=new(0,0,80,80){Items=unknown};",
        "ListView l=new(0,0,80,80){Items=d,Search=d};",
        "ListView l=new(0,0,80,80){Items=d,RowHeight=0};",
        "ListView l=new(0,0,80,80){Items=d,Text=\"fake\"};",
        "ListView l=new(0,0,80,80){Items=d}; wire l.Click=>d.Cancel();",
        "wire l.Click=>d.Cancel(); ListView l=new(0,0,80,80){Items=d};",
        "ListView l=new(0,0,80,80){Items=d}; wire l.Activate=>d.Open();",
        R"(Button b=new(0,0,80,40){Text="Go",RequiresSelection=d};)",
        R"(Button b=new(0,0,80,40){Text="Go",RequiresSelection=l}; ListView l=new(0,0,80,80){Items=d};)",
        "ListView l=new(0,0,80,80){Items=d}; Text b=new(0,0,80,40){RequiresSelection=l};",
        "Text l=new(0,0,80,80){Text=d.Loading};",
        "Text l=new(0,0,80,80){Visible=d.Selected};",
        "Text l=new(0,0,80,80){Visible=d.Count};",
        "Text l=new(0,0,80,80){Visible=d.Count == -1};",
        "Text l=new(0,0,80,80){Visible=d.Count != 4294967297};",
        "Text l=new(0,0,80,80){Visible=d.Count == 9999999999999999999999};",
        "Text l=new(0,0,80,80){Visible=d.Count == true};",
        "ListView l=new(0,0,80,80){Items=d}; Text t=new(0,0,80,80){Visible=l.Count == d.Count};"
    }) reject([&]{Scene s(std::string("view Test(100,100){ source d; ")+body+"}");});
}

void lemon(const std::string& code) {
    for (auto [w,h]: {std::pair{320,640},{420,810},{618,1338},{850,570},{1024,820},{1338,618},{1440,900},{2160,1350}}) {
        App a(code);
        auto frame=[&]{a.frame(w,h);};
        auto checkLayout=[&] {
            const auto& rows=a.ui.snapshot().rows;
            for (const auto& item:rows) {
                if (!item.canFocus()) continue;
                auto b=item.bounds;
                CHECK(b.x>=0 && b.y>=0 && b.x+b.w<=w+.01f && b.y+b.h<=h+.01f);
                for (const auto& other:rows) {
                    if (item.id>=other.id || !other.canFocus()) continue;
                    auto c=other.bounds;
                    if (b.x+b.w>c.x+.01f && c.x+c.w>b.x+.01f && b.y+b.h>c.y+.01f && c.y+c.h>b.y+.01f)
                        throw std::runtime_error(a.s.layout()+": "+item.key+" overlaps "+other.key);
                }
            }
            CHECK(!a.s.sample(0,true).commands.empty());
        };
        a.s.setItems("catalog",numbers(1000));
        a.s.navigate("Library"); frame();
        checkLayout();
        CHECK(!a.row("bottom").bounds.h && !a.ui.invoke("pickAlpine"));
        CHECK(a.ui.focusSearch() && a.ui.editText({EditKind::Insert,"row 952"}));
        a.ui.route({InputKind::ArrowDown}); frame();
        CHECK(a.row("instances/952").focused && a.row("matches").text=="1");
        a.ui.route({InputKind::Enter}); frame();
        CHECK(a.s.page()=="Home" && a.row("chosen").text=="row 952");
        CHECK(!a.ui.invoke("instances/952"));
        checkLayout();
        a.s.back(); frame();
        CHECK(a.s.page()=="Library" && *a.row("instances/952").selected);
        checkLayout();
        CHECK(a.ui.invoke("identity")); frame();
        CHECK(a.s.activeLayer()=="accountMenu" && !a.ui.invoke("instances/952"));
        a.s.setItems("catalog",{}); frame();
        CHECK(a.row("changeUser").focused);
        a.ui.route({InputKind::Cancel}); frame();
        CHECK(a.row("emptyCatalog").bounds.h && !a.row("noMatches").bounds.h && a.value("instances.Key")==-1);
        a.s.setItems("catalog",numbers(1)); frame();
        CHECK(!a.row("emptyCatalog").bounds.h && a.row("noMatches").bounds.h);
        CHECK(a.row("noMatches").name=="没有匹配的实例，请更换关键词");
    }
}
}
int main(int argc,char** argv) try {
    CHECK(argc==2);
    std::ifstream file(argv[1],std::ios::binary);
    CHECK(file);
    language(); scale(); updates(); workers(); adjacent();
    std::string code{std::istreambuf_iterator<char>(file),{}};
    lemon(code);
    countConditions();
    catalogStates(code);
    longLabels(code);
    lemonRefresh(code);
    lemonLaunch(code);
    noticeCaptions();
    noticeValidation();
    demoStatus(code);
    selectionButtons();
    searchBatch(code);
    emptySearch();
    refreshActivation();
    sparseActivation();
    sparseRetry();
    activationOrder();
    std::cout<<"Fast data and Lemon passed\n";
} catch (const std::exception& ex) {
    std::cerr<<ex.what()<<'\n';
    return 1;
}
