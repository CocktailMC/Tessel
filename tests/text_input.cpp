#include <tessel/paint.hpp>
#include "editor.hpp"
#include "utf8.hpp"
#include <iostream>

using namespace tessel;
using enum InputKind;
using enum EditKind;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while(false)
template<class F> void reject(F f) {
    try { f(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("invalid text accepted");
}

struct Search {
    Graph g;
    Column ui{g,{0,0}};
    TextField query=ui.textField("query","搜索");
    Counter submits=g.counter("submits");
    int filters=0;
    std::vector<std::string> chunks;
    Search() {
        ListModel colors({{8,"红色"},{42,"浅蓝"},{2,"深蓝"}});
        auto hits=g.map<std::string,ListModel>("hits",[this,colors](const std::string& pattern) {
            ++filters;
            return colors.filter([&](const auto& item){return item.label.find(pattern)!=std::string::npos;});
        });
        auto list=ui.keyedList("items");
        g.wire(query.value,hits.in);
        g.wire(hits.out,list.items);
        g.wire(g.source<std::int64_t>("offset",0),list.first);
        g.wire(query.submit,submits.inc);
        auto log=g.effect<std::string>("chunks",[this](auto s){chunks.push_back(s);});
        g.wire(query.inserted,log);
    }
    const Snapshot& update(int w=300) { return ui.update(w,200); }
};

void segmentNavigation() {
    Search app;
    auto& ui=app.ui;
    ui.record(true);
    app.update();
    CHECK(!ui.editText({SegmentLeft}));
    ui.route({Tab});
    reject([&]{ ui.editText({SegmentRight,"x"}); });
    reject([&]{ ui.editText({SegmentLeft,{},2}); });
    reject([&]{ ui.editText({SegmentRight,{},0,1}); });
    CHECK(ui.editText({Compose,"pin"}));
    CHECK(!ui.editText({SegmentLeft}) && !ui.editText({SegmentRight,{},-1,0,true}));
    CHECK(ui.editText({Insert,"C:\\资料//报告🍵.md"}));
    CHECK(ui.editText({SegmentLeft}) && ui.editText({SegmentLeft}));
    CHECK(ui.editText({SegmentRight,{},-1,0,true}));
    CHECK(app.g.frame()==0 && app.chunks.empty() && app.g.read(app.query.value).empty());
    auto expect=[&](int anchor,int caret) {
        CHECK((app.update().rows[0].editor==TextView{anchor,caret}));
        CHECK(app.chunks.size()==1 && app.filters==2);
    };
    expect(7,10);
    CHECK(ui.editText({SegmentLeft,{},0,0,true}));
    expect(7,7);
    CHECK(ui.editText({SegmentLeft,{},0,0,true}));
    expect(7,3);
    CHECK(ui.editText({SegmentLeft}));
    expect(3,3);
    CHECK(ui.editText({SegmentRight}));
    expect(5,5);
    CHECK(ui.editText({SegmentRight,{},-1,0,true}));
    expect(5,10);
    CHECK(ui.editText({SegmentRight}));
    expect(10,10);
    CHECK(ui.editText({SegmentRight}) && ui.editText({SegmentRight}));
    expect(13,13);
    CHECK(ui.editText({Home}) && ui.editText({SegmentLeft}));
    expect(0,0);
    auto tape=app.g.stopRecording();
    CHECK(tape.find("\ntext 8 10 0 1 0:\n")!=tape.npos);
    CHECK(tape.find("\ntext 24 ")==tape.npos && tape.find("\ntext 25 ")==tape.npos);
    Search copy;
    copy.ui.replay(tape);
    CHECK(copy.ui.inspect(true)==ui.inspect(true) && copy.chunks.empty());

    // Discarding queued input must discard the derived Place as well.
    CHECK(ui.editText({End}) && ui.editText({SegmentLeft}));
    app.g.discardInputs();
    CHECK(ui.editText({SegmentRight}));
    expect(1,1);
}

void segmentSeparators() {
    for (auto separator:{" ","//","\\",".-_:", "／＼．＿－：","，。、","\u00a0\u1680\u2005\u202f\u205f\u3000"}) {
        detail::Editor editor(std::string("甲🍵")+separator+"e\u0301");
        int n=editor.length;
        auto move=[&](EditKind kind,int expected) {
            editor=detail::reduceEdit(std::move(editor),{kind});
            CHECK(editor.caret==expected && editor.anchor==expected);
        };
        move(SegmentLeft,n-2);
        move(SegmentLeft,0);
        move(SegmentRight,2);
        move(SegmentRight,n);
    }
    for (auto value:{""," /- "}) {
        detail::Editor editor(value);
        auto start=detail::reduceEdit(editor,{SegmentLeft});
        CHECK(start.caret==0);
        auto end=detail::reduceEdit(start,{SegmentRight});
        CHECK(end.caret==editor.length);
    }
    detail::Editor padded("..🍵  ");
    auto first=detail::reduceEdit(padded,{SegmentLeft});
    CHECK(first.caret==2 && detail::reduceEdit(first,{SegmentLeft}).caret==0);
    auto last=detail::reduceEdit(first,{SegmentRight});
    CHECK(last.caret==3 && detail::reduceEdit(last,{SegmentRight}).caret==5);
}

void composition() {
    Search s;
    auto& ui=s.ui;
    ui.record(true);
    auto start=s.update();
    CHECK(start.rows.size()==4 && s.filters==1);
    CHECK(!ui.editText({Insert,"ignored"}) && !ui.invoke("query"));
    ui.route({Tab});
    CHECK(ui.focusedField() && ui.editText({Compose,"lan",1,99}));
    CHECK(!ui.editText({Backspace}));
    ui.route({Enter});
    ui.route({Space});
    auto preedit=s.update();
    auto& row=preedit.rows.at(0);
    CHECK(row.focused && row.editor && row.editor->preedit=="lan");
    CHECK(row.editor->start==1 && row.editor->length==2 && row.text.empty());
    CHECK(preedit.rows.size()==4 && s.filters==1 && s.chunks.empty() && s.g.read(s.submits.value)==0);
    CHECK(svg(preedit).find(">lan</text>")!=std::string::npos);
    CHECK(ui.inspect().find("lan")==std::string::npos);
    CHECK(ui.editText({Compose,"蓝",-1,-1}));
    CHECK(s.update().rows[0].editor->start==1);
    CHECK(ui.editText({Compose,""}));
    CHECK(ui.editText({Insert,"蓝"}));
    ui.route({Enter});
    ui.route({Enter,0,0,false,true});
    auto result=s.update();
    CHECK(result.rows.size()==3 && result.rows[1].key=="items/42");
    CHECK(s.g.read(s.query.value)=="蓝" && s.filters==2);
    CHECK(s.g.read(s.submits.value)==1 && s.chunks==std::vector<std::string>{"蓝"});
    CHECK(preedit.rows[0].editor->preedit=="lan" && result.rows[0].editor->preedit.empty());
    CHECK(ui.editText({SelectAll}));
    CHECK(ui.editText({Insert,"浅"}));
    CHECK(ui.editText({Insert,"蓝"}));
    auto last=s.update();
    CHECK(last.rows.size()==2 && s.filters==3 && s.g.read(s.query.value)=="浅蓝");
    CHECK((s.chunks==std::vector<std::string>{"蓝","浅","蓝"}));
    auto tape=s.g.stopRecording();
    Search replay;
    auto bad=tape;
    auto pos=bad.find("3:lan");
    CHECK(pos!=std::string::npos);
    bad[pos+2]=char(0xff);
    reject([&]{replay.ui.replay(bad);});
    CHECK(replay.g.frame()==0 && replay.ui.snapshot().rows.empty());
    replay.ui.replay(tape);
    CHECK(replay.chunks.empty() && replay.ui.inspect(true)==ui.inspect(true));
    CHECK(svg(replay.ui.snapshot())==svg(last));
}

void editing() {
    Search s;
    auto& ui=s.ui;
    s.update();
    ui.route({Down,20,15});
    CHECK(ui.focusedField() && !ui.captured());
    ui.route({Up,20,15});
    CHECK(ui.editText({Insert,"A中🍵Z"}));
    s.update();
    CHECK(ui.focusedField()->editor->caret==4);
    CHECK(ui.editText({Left}));
    CHECK(ui.editText({Backspace}));
    s.update();
    CHECK(s.g.read(s.query.value)=="A中Z" && ui.focusedField()->editor->caret==2);
    CHECK(ui.editText({Home}));
    CHECK(ui.editText({Right,{},-1,0,true}));
    CHECK(ui.editText({Right,{},-1,0,true}));
    s.update();
    CHECK(ui.focusedField()->editor->anchor==0 && ui.focusedField()->editor->caret==2);
    CHECK(ui.editText({Compose,"新",0,1}));
    CHECK(svg(s.update()).find(">新Z</text>")!=std::string::npos);
    ui.route({Cancel});
    CHECK(s.update().rows[0].text=="A中Z");
    CHECK(ui.editText({Insert,"&"}));
    CHECK(svg(s.update()).find("&amp;Z")!=std::string::npos);
    CHECK(ui.editText({DeleteForward}));
    CHECK(ui.editText({Place,{},0}));
    CHECK(ui.editText({Insert,"🍵"}));
    CHECK(s.update().rows[0].text=="🍵&");
    CHECK(ui.editText({End}));
    CHECK(ui.editText({Insert,"abcdefghijklmnopqrstuvwxyz"}));
    auto narrow=svg(s.update(68));
    CHECK(narrow.find("z</text>")!=std::string::npos && narrow.find("abc")==std::string::npos);
    CHECK(ui.editText({SelectAll}) && ui.editText({Backspace}));
    CHECK(s.update().rows[0].text.empty());
    CHECK(ui.editText({Compose,"abc"}));
    ui.route({Tab});
    CHECK(!ui.focusedField() && !ui.editText({Insert,"ignored"}));
    ui.route({Tab,0,0,true});
    CHECK(s.update().rows[0].editor->preedit.empty());
    CHECK(ui.editText({Compose,"abc"}));
    ui.route({Blur});
    CHECK(!ui.focusedField() && s.update().rows[0].editor->preedit.empty());
}

void singleLine() {
    auto fixed=[](int,char32_t,char32_t) {return 10;};
    CHECK(detail::fitLine("AB中🍵xyz",70,16,fixed)=="AB中🍵xyz");
    CHECK(detail::fitLine("AB中🍵xyz",60,16,fixed)=="AB中…yz");
    CHECK(detail::fitLine("🍵中文名🍵",30,16,fixed)=="🍵…🍵");
    CHECK(detail::fitLine("abc",10,16,fixed)=="…");
    CHECK(detail::fitLine("abc",9,16,fixed).empty());
    CHECK(detail::fitLine("",9,16,fixed).empty());
    CHECK(detail::fitLine("a\nb",100,16,fixed)=="a…b");
    CHECK(detail::fitLine("a\xff",100,16,fixed)=="a…");
    // Both pairs touching the ellipsis must fit, not just isolated advances.
    auto kern=[](int,char32_t a,char32_t b) {
        if (a==U'…' && b==U'z') return 13;
        if (a==U'B' && b==U'…') return 14;
        return 10;
    };
    CHECK(detail::fitLine("ABCxyz",43,16,kern)=="A…z");
    LineCaption caption{"AB","C"};
    CHECK(detail::fitCaption("ABcd🍵xy",caption,70,16,fixed)=="ABcd🍵xy");
    CHECK(detail::fitCaption("ABcd🍵xy",caption,60,16,fixed)=="AB…🍵xy");
    CHECK(detail::fitCaption("ABcd🍵xy",caption,50,16,fixed)=="AB…xy");
    CHECK(detail::fitCaption("ABcd🍵xy",caption,30,16,fixed)=="AB…");
    CHECK(detail::fitCaption("ABcd🍵xy",caption,29.9f,16,fixed)=="AB");
    CHECK(detail::fitCaption("ABcd🍵xy",caption,19,16,fixed)=="C");
    CHECK(detail::fitCaption("ABcd🍵xy",caption,9,16,fixed).empty());
    CHECK(detail::fitCaption("ABxyz",caption,47,16,kern)=="AB…z");
    CHECK(detail::fitCaption("ABxyz",caption,46,16,kern)=="AB…");
    CHECK(detail::fitCaption("abcdef",caption,40,16,fixed)==detail::fitLine("abcdef",40,16,fixed));
    CHECK(detail::fitCaption("选中第2行    XYZ",{"选中第2行","#2"},40,16,fixed)=="#2…Z");
    CHECK(detail::fitCaption("已选条目已移除",{"已选条目已移除","已移除"},50,16,fixed)=="已移除");
    LineCaption counts{"匹配 123 行，共 456 行","123/456",{"123 行","123"}};
    CHECK(detail::fitCaption(counts.title,counts,70,16,fixed)=="123/456");
    CHECK(detail::fitCaption(counts.title,counts,69.9f,16,fixed)=="123 行");
    CHECK(detail::fitCaption(counts.title,counts,30,16,fixed)=="123");
    CHECK(detail::fitCaption(counts.title,counts,29.9f,16,fixed)=="…");
    CHECK(detail::fitCaption(counts.title,counts,9,16,fixed).empty());
    CHECK(detail::fitCaption(counts.title,{counts.title,"1234"},30,16,fixed)=="1…4");
    // A rejected candidate cannot leak its width or last scalar to the
    // next one. The accepted heading still kerns with the ellipsis.
    LineCaption state{"一二三四五","ABCDE",{"","A\n","AB","C"}};
    CHECK(detail::fitCaption(state.title+"xyz",state,47,16,kern)=="AB…z");
    CHECK(detail::fitCaption(state.title+"xyz",state,46,16,kern)=="AB…");
    CHECK(detail::fitCaption(state.title+"xyz",state,19,16,fixed)=="C");
    CHECK(detail::fitCaption(state.title,state,10,16,fixed)=="C");
    int calls=0;
    auto tiny=[&](int,char32_t,char32_t) {++calls; return 0;};
    auto line=detail::fitLine("根"+std::string(1024*1024,'x')+"尾",64,16,tiny);
    CHECK(calls<256 && line.starts_with("根") && line.ends_with("尾") && line.find("…")!=line.npos);
    calls=0;
    auto fitted=detail::fitCaption("AB"+std::string(1024*1024,'x')+"尾",caption,64,16,tiny);
    // One forward scan, then two pairs per possible suffix scalar.
    CHECK(calls<=3*64+2 && fitted.starts_with("AB…") && fitted.ends_with("尾"));
}

void measuredViewport() {
    RowSnapshot row{};
    row.bounds={0,0,44,42}; // 22px after padding and caret
    row.pixels=16;
    row.text="A中🍵Z";
    row.focused=true;
    row.editor=TextView{1,3};
    auto measure=[](int,char32_t before,char32_t cp) {
        if (cp==U'🍵') return before ? 10 : 14;
        if (cp<128) return 5;
        return before ? 9 : 12;
    };
    auto line=detail::layoutField(row,measure);
    CHECK(line.first==1 && line.visible=="中🍵");
    CHECK(line.x(0)==10 && line.x(1)==10 && line.x(2)==22 && line.x(3)==32);
    CHECK(line.hit(15)==1 && line.hit(16)==2 && line.hit(27)==3);
    row.editor=TextView{3,1};
    CHECK(detail::layoutField(row,measure).visible=="中🍵");
    row.editor=TextView{4,0};
    CHECK(detail::layoutField(row,measure).visible=="A中");
    row.editor=TextView{3,1,"字🍵",2,0};
    line=detail::layoutField(row,measure);
    CHECK(line.visible=="字🍵" && line.begin==1 && line.end==3 && line.caret==3);
    row.editor=TextView{4,4};
    row.focused=false;
    CHECK(detail::layoutField(row,measure).visible=="A中");
    row.bounds.w=23;
    row.focused=true;
    line=detail::layoutField(row,measure);
    CHECK(line.visible.empty() && line.first==4 && line.hit(0)==4);
}

int fixedAdvance(int,char32_t,char32_t) { return 10; }
void pointer(Column& ui,Input in,std::uint64_t now=0) {
    detail::TextDrag::route(ui,in,fixedAdvance,now);
}

void fieldPreview() {
    RowSnapshot row{};
    row.bounds={0,0,92,42};
    row.pixels=16;
    row.text="AB…C中🍵XYZ尾";
    row.editor=TextView{10,10};
    auto line=detail::layoutField(row,fixedAdvance);
    CHECK(line.visible=="AB……YZ尾" && line.gap);
    CHECK(line.hit(20)==1 && line.hit(30)==2 && line.hit(40)==3);
    CHECK(line.hit(44)==3 && line.hit(45)==7 && line.hit(50)==7);
    CHECK(line.hit(60)==8 && line.hit(80)==10);
    CHECK(line.x(3)==40 && line.x(5)==45 && line.x(7)==50 && line.x(10)==80);
    auto left=line;
    left.reveal(row,3,fixedAdvance);
    CHECK(!left.gap && left.first==0 && left.visible=="AB…C中🍵X" && left.canScroll(1));
    line.reveal(row,7,fixedAdvance);
    CHECK(!line.gap && line.first==3 && line.visible=="C中🍵XYZ尾" && line.canScroll(-1));
    row.focused=true;
    CHECK(detail::layoutField(row,fixedAdvance).visible==line.visible);
    row.editor=TextView{9,9};
    auto reopened=detail::layoutField(row,fixedAdvance);
    CHECK(reopened.visible==line.visible && reopened.x(9)==70 && reopened.caret==9);
    row.editor=TextView{1,1};
    CHECK(detail::layoutField(row,fixedAdvance).visible==left.visible);
    row.editor=TextView{10,10,"字",1,0};
    CHECK(detail::layoutField(row,fixedAdvance).visible=="中🍵XYZ尾字");
    row.focused=false;
    CHECK(!detail::layoutField(row,fixedAdvance).gap);
    row.editor=TextView{10,10};
    row.bounds.w=62;
    CHECK(detail::layoutField(row,fixedAdvance).visible=="AB…C");
    row.bounds.w=122;
    CHECK(detail::layoutField(row,fixedAdvance).visible==row.text);

    int calls=0;
    constexpr int size=1<<20;
    row.bounds.w=92;
    row.text=std::string(size,'q')+"中🍵Z";
    line=detail::layoutField(row,[&](int,char32_t,char32_t){ ++calls; return 10; });
    CHECK(calls<70 && line.visible=="qqq…中🍵Z" && line.hit(60)==size+1);

    Graph g;
    Column ui(g,{0,0});
    row.text="Query…"+std::string(60,'y')+"终点";
    auto field=ui.textField("q","Query",row.text);
    auto& view=ui.update(200,100);
    auto shortText=detail::layoutField(view.rows[0],{}).visible;
    CHECK(shortText.starts_with("Query…") && shortText.ends_with("终点"));
    CHECK(svg(view).find(shortText)!=std::string::npos && svg(view).find("textLength=")!=std::string::npos);
    CHECK(g.read(field.value)==row.text && view.rows[0].text==row.text && view.rows[0].name=="Query");
    ui.route({Tab});
    CHECK(svg(ui.update(200,100)).find(shortText)==std::string::npos);
}

void previewDrag() {
    using Drag=detail::TextDrag;
    struct Panel {
        Graph g;
        Column ui{g,{0,0}};
        TextField field=ui.textField("q","Query","ABCWWWWxyz");
        Button next=ui.button("next","Next");
        const RowSnapshot& update() { return ui.update(92,120).rows[0]; }
    } app;
    auto& ui=app.ui;
    auto measure=[](int,char32_t,char32_t cp){return cp==U'W' ? 50 : 10;};
    auto send=[&](Input in){Drag::route(ui,in,measure,0);};
    ui.record(true);
    CHECK(detail::layoutField(app.update(),measure).visible=="ABC…xyz");
    send({Down,51,15});
    CHECK((app.update().editor==TextView{7,7}));
    auto held=Drag::held(ui);
    CHECK(held && !held->gap && held->visible=="xyz" && held->hit(51)==10);
    // Expanding the suffix must not select text on a stationary release.
    send({Move,51,70});
    send({Up,51,70});
    CHECK((app.update().editor==TextView{7,7} && !ui.captured()));
    CHECK(detail::layoutField(ui.snapshot().rows[0],measure).visible=="xyz");
    ui.route({Tab});
    CHECK(!app.update().focused);
    send({Down,51,15});
    send({Move,120,15});
    send({Up,120,15});
    CHECK((app.update().editor==TextView{7,10}));
    ui.route({Tab});
    app.update();
    send({Down,20,15,true});
    send({Up,20,15});
    CHECK((app.update().editor==TextView{7,1}));
    ui.route({Tab});
    app.update();
    send({Down,51,15});
    send({Move,0,15});
    CHECK(Drag::wait(ui,0)==180 && Drag::scroll(ui,measure,180));
    send({Up,0,15});
    CHECK((app.update().editor==TextView{7,6}));
    CHECK(app.g.read(app.field.value)=="ABCWWWWxyz");
    Panel copy;
    copy.ui.replay(app.g.stopRecording());
    CHECK(copy.ui.inspect(true)==ui.inspect(true) && svg(copy.ui.snapshot())==svg(ui.snapshot()));
}

void dragScroll() {
    using Drag=detail::TextDrag;
    struct Panel {
        Graph g;
        Column ui{g,{0,0}};
        TextField field=ui.textField("q","Query","A中🍵BCD字Z");
        const RowSnapshot& update() { return ui.update(52,100).rows.at(0); }
    } app;
    auto& ui=app.ui;
    auto step=[&](std::uint64_t now) { return Drag::scroll(ui,fixedAdvance,now); };
    ui.record(true);
    app.update();
    pointer(ui,{Down,20,15},100);
    pointer(ui,{Move,51,80},200);
    CHECK((app.update().editor==TextView{1,3}));
    CHECK(Drag::held(ui)->visible=="A中🍵" && Drag::wait(ui,200)==180);
    pointer(ui,{Move,85,80},270);
    CHECK(Drag::wait(ui,270)==110 && !step(379) && !ui.pending());
    CHECK(step(380) && ui.pending() && Drag::wait(ui,380)==45);
    CHECK((app.update().editor==TextView{1,4}));
    CHECK(Drag::held(ui)->visible=="中🍵B" && !step(424));
    CHECK(step(2000) && !step(2000)); // one step despite a stalled frame
    CHECK((app.update().editor==TextView{1,5}));
    CHECK(Drag::held(ui)->visible=="🍵BC");

    // Reversing switches to the other edge and starts a fresh dwell.
    pointer(ui,{Move,0,15},2001);
    CHECK((app.update().editor==TextView{1,2}));
    CHECK(!step(2045) && step(2181));
    CHECK((app.update().editor==TextView{1,1}));
    CHECK(step(2226) && Drag::wait(ui,2226)<0);
    CHECK((app.update().editor==TextView{1,0}));
    CHECK(Drag::held(ui)->visible=="A中🍵" && !step(3000) && !ui.pending());
    pointer(ui,{Move,60,15},3100);
    pointer(ui,{Move,25,15},3200);
    app.update();
    CHECK(Drag::wait(ui,3200)<0 && !step(3500) && !ui.pending());
    pointer(ui,{Move,60,15},3600);
    app.update();
    for (int i=0;i<5;++i) {
        CHECK(step(3780+i*45));
        CHECK((app.update().editor==TextView{1,4+i}));
    }
    CHECK(Drag::held(ui)->visible=="D字Z" && Drag::wait(ui,4000)<0);
    pointer(ui,{Up,60,15},4010);
    CHECK(!app.g.pending() && !ui.captured());
    CHECK(ui.editText({Insert,"茶"}) && app.update().text=="A茶");
    Panel replay;
    replay.ui.replay(app.g.stopRecording());
    CHECK(replay.ui.inspect(true)==ui.inspect(true) && svg(replay.ui.snapshot())==svg(ui.snapshot()));

    for (auto kind:{Up,Cancel,Blur}) {
        Panel other;
        other.update();
        pointer(other.ui,{Down,48,15});
        CHECK(Drag::wait(other.ui,0)<0); // a click in the padding stays still
        pointer(other.ui,{Move,60,15});
        other.update();
        CHECK(Drag::wait(other.ui,180)==0);
        pointer(other.ui,{kind,60,15},180);
        CHECK(!other.ui.captured() && Drag::wait(other.ui,180)<0);
        CHECK(!Drag::scroll(other.ui,fixedAdvance,180) && !other.g.pending());
    }
}

void scrollMetrics() {
    RowSnapshot row{};
    row.editor=TextView{};
    row.text="中a🍵iX";
    row.bounds={0,0,44,42}; // 22px of text
    auto kern=[](int,char32_t prev,char32_t cp) {
        if (cp==U'中') return 17;
        if (cp==U'🍵') return prev ? 10 : 14;
        return cp=='a' ? 5 : cp=='i' ? 4 : 7;
    };
    auto line=detail::layoutField(row,kern);
    CHECK(line.visible=="中a" && line.canScroll(1) && !line.canScroll(-1));
    line=line.scroll(row,1,kern);
    CHECK(line.visible=="a🍵i" && line.firstByte==3 && line.caret==4 && line.hit(50)==4);
    line=line.scroll(row,1,kern);
    CHECK(line.visible=="iX" && line.caret==5 && !line.canScroll(1));
    line=line.scroll(row,-1,kern);
    CHECK(line.visible=="🍵i" && line.firstByte==4 && line.caret==2);
    row.bounds.w=20;
    CHECK(!detail::layoutField(row,kern).canScroll(1));

    row.bounds.w=62;
    row.text=std::string(1024*1024,'x')+"字🍵abcd";
    row.focused=true;
    row.editor=TextView{1024*1024+6,1024*1024+6};
    line=detail::layoutField(row,fixedAdvance);
    int calls=0;
    auto counted=[&](int,char32_t,char32_t) { ++calls; return 10; };
    line=line.scroll(row,-1,counted);
    CHECK(line.visible=="🍵abc" && calls<=6);
    line=line.scroll(row,1,counted);
    CHECK(line.visible=="abcd" && calls<=22);
}

void decodeScalars() {
    std::string_view bytes="\x7f\xc2\x80\xdf\xbf\xe0\xa0\x80\xed\x9f\xbf\xee\x80\x80"
                           "\xef\xbf\xbd\xef\xbf\xbf\xf0\x90\x80\x80\xf4\x8f\xbf\xbf";
    bool valid=true;
    for (char32_t cp:{0x7f,0x80,0x7ff,0x800,0xd7ff,0xe000,0xfffd,0xffff,0x10000,0x10ffff}) {
        CHECK(!bytes.empty() && detail::nextScalar(bytes,&valid)==cp && valid);
    }
    CHECK(bytes.empty());
    // A broken scalar consumes just its lead and any continuation bytes.
    // The next letter must remain available to layout and glyph fallback.
    for (auto bad:{"\x80","\xc0","\xc2","\xe2","\xe2\x82","\xf0\x9f\x8d","\xe0\x9f\xbf",
                   "\xed\xa0\x80","\xf0\x8f\xbf\xbf","\xf4\x90\x80\x80","\xf5"}) {
        auto text=std::string(bad)+"Z";
        bytes=text;
        valid=true;
        CHECK(detail::nextScalar(bytes,&valid)==0xfffd && !valid && bytes=="Z");
        CHECK(detail::nextScalar(bytes)==U'Z' && bytes.empty());
        bytes=bad;
        CHECK(detail::nextScalar(bytes)==0xfffd && bytes.empty());
    }
}

void validateRuns() {
    // Try every byte within and across two words at different alignments.
    // Non-ASCII bytes here are isolated, never part of a valid sequence.
    std::string storage(32,' ');
    for (int offset=0;offset<8;++offset) {
        auto text=std::string_view(storage).substr(offset,17);
        for (int i=0;i<17;++i) {
            for (int c=0;c<256;++c) {
                storage[offset+i]=char(c);
                if (c>=32 && c<=126) CHECK(detail::validateText(text)==17);
                else reject([&]{detail::validateText(text);});
            }
            storage[offset+i]=' ';
        }
    }
    for (int n=0;n<=25;++n) {
        auto part=std::string(n,'~');
        auto text=part+"é"+part+"中"+part+"🍵"+part;
        CHECK(detail::validateText(text)==4*n+3);
        CHECK(detail::byteAt(text,3*n+2)==std::size_t(3*n+5));
        for (auto bad:{"\xc2\x80","\xc2\x9f","\xe2\x80\xa8","\xe2\x80\xa9",
                       "\xef\xbf\xbe","\xef\xbf\xbf","\xc0\xaf","\xed\xa0\x80","\xf0\x9f"}) {
            reject([&]{detail::validateText(part+bad+part);});
        }
    }
}

void scalarRanges() {
    // Build an independent table of known UTF-8 boundaries. Vary the
    // alignment, scalar widths and the lengths of the ASCII runs.
    auto verify=[](std::string_view text,const std::vector<std::size_t>& boundaries) {
        detail::ValidatedText line{text,detail::validateText(text)};
        CHECK(std::size_t(line.count)+1==boundaries.size());
        for (int i=0;i<=line.count;++i) {
            CHECK(line.byteAt(i)==boundaries[i]);
            for (int j=i;j<=line.count;++j) {
                auto [start,length]=line.range(i,j);
                CHECK(start==boundaries[i] && start+length==boundaries[j]);
            }
        }
    };
    verify("",{0});
    for (int padding=0;padding<8;++padding) {
        std::string storage(padding,' ');
        std::vector<std::size_t> boundaries{0};
        auto add=[&](std::string_view scalar) {
            storage+=scalar;
            boundaries.push_back(storage.size()-padding);
        };
        for (int i=0;i<37;++i) add("a");
        verify(std::string_view(storage).substr(padding),boundaries);
        for (int i=0;i<13;++i) {
            for (auto scalar:{"🍵","é","x","中","\u0301"}) add(scalar);
        }
        for (int i=0;i<padding;++i) add("Z");
        verify(std::string_view(storage).substr(padding),boundaries);
    }
}

void longComposition() {
    RowSnapshot row{};
    row.bounds={0,0,62,42};
    row.pixels=16;
    row.focused=true;
    constexpr int prefix=32768;
    row.text=std::string(prefix,'x')+"甲🍵é中B字Z";
    row.editor=TextView{prefix+6,prefix+1};
    auto line=detail::layoutField(row,fixedAdvance);
    CHECK(line.first==prefix+1 && line.firstByte==prefix+3 && line.visible=="🍵é中B");
    row.editor=TextView{prefix+6,prefix+1,"新🍵",2,0};
    line=detail::layoutField(row,fixedAdvance);
    CHECK(line.visible=="x甲新🍵" && line.caret==prefix+3);
    CHECK(line.begin==prefix+1 && line.end==prefix+3 && row.text.ends_with("甲🍵é中B字Z"));
}

void scalarCountAfterReplacement() {
    detail::Editor state("A中🍵Z");
    auto apply=[&](TextEdit edit) {
        state=detail::reduceEdit(std::move(state),edit);
        CHECK(state.length==detail::validateText(state.value));
        CHECK(state.caret>=0 && state.caret<=state.length);
        CHECK(state.anchor>=0 && state.anchor<=state.length);
    };
    apply({Place,{},3});
    apply({Place,{},1,0,true});
    apply({Insert,"茶"});
    apply({Place,{},999});
    CHECK(state.value=="A茶Z" && state.caret==3);
    apply({Backspace});
    apply({Home});
    apply({DeleteForward});
    apply({End});
    CHECK(state.value=="茶" && state.caret==1);
    apply({SelectAll});
    apply({Backspace});
    apply({Insert,"新🍵"});
    CHECK(state.value=="新🍵" && state.caret==2);
}

void dragSelection() {
    struct Panel {
        Graph g;
        Column ui{g,{0,0}};
        TextField field=ui.textField("q","Query","A中🍵Z");
        Counter clicks=g.counter("clicks");
        int filters=0;
        Panel() {
            auto length=g.map<std::string,int>("size",[this](const std::string& value){
                ++filters;
                return int(value.size());
            });
            g.wire(field.value,length.in);
            g.wire(ui.button("apply","Apply").activate,clicks.inc);
        }
        const RowSnapshot& update() { return ui.update(200,160).rows[0]; }
    } app;
    struct Clipboard final : TextClipboard {
        std::string text;
        std::string readText() override { return text; }
        bool writeText(const std::string& s) override { text=s; return true; }
    } clip;
    auto& ui=app.ui;
    ui.record(true);
    app.update();
    pointer(ui,{Down,20,15});
    CHECK(ui.captured() && ui.focusedField());
    pointer(ui,{Move,40,60});
    CHECK((app.update().editor==TextView{1,3}));
    CHECK(ui.captured() && ui.snapshot().rows[1].hovered);
    pointer(ui,{Move,41,60});
    CHECK(!app.g.pending());
    pointer(ui,{Up,40,60});
    CHECK(!ui.captured() && !app.g.pending());
    CHECK(ui.clipboard(ClipboardAction::Copy,clip) && clip.text=="中🍵");
    app.update();
    CHECK(app.filters==1 && app.g.read(app.clicks.value)==0);
    // Shift keeps the original anchor. A release can be the only motion.
    pointer(ui,{Down,40,15,true});
    ui.route({Leave});
    pointer(ui,{Up,-120,60});
    CHECK((app.update().editor==TextView{1,0}));
    pointer(ui,{Down,40,15});
    pointer(ui,{Move,250,15});
    pointer(ui,{Up,20,15});
    CHECK(ui.clipboard(ClipboardAction::Cut,clip) && clip.text=="中🍵");
    CHECK(app.update().text=="AZ" && app.filters==2);
    auto tape=app.g.stopRecording();
    Panel replay;
    replay.ui.replay(tape);
    CHECK(replay.ui.inspect(true)==ui.inspect(true));
    CHECK(svg(ui.snapshot())==svg(replay.ui.snapshot()) && !replay.ui.captured());
}

void dragViewportAndCancellation() {
    Graph g;
    Column ui(g,{0,0});
    auto query=ui.textField("q","Query","ABCDEFGH");
    auto list=ui.virtualList("results",2,[](auto){return "item";});
    ui.bindSearch(query.value,list.activate);
    g.wire(g.source<std::int64_t>("offset",0),list.first);
    auto update=[&] { ui.update(62,160); }; // four visible glyphs
    update();
    ui.route({Tab});
    update();
    pointer(ui,{Down,20,15});
    CHECK(!ui.focusSearch());
    update();
    auto held=detail::TextDrag::held(ui);
    CHECK(held && held->visible=="EFGH" && held->caret==5 && held->anchor==5);
    pointer(ui,{Move,36,60});
    update();
    held=detail::TextDrag::held(ui);
    CHECK(held && held->visible=="EFGH" && held->caret==7 && held->anchor==5);
    pointer(ui,{Up,500,60});
    update();
    CHECK(!ui.captured() && (ui.focusedField()->editor==TextView{5,8}));
    for (auto kind:{Cancel,Tab,Blur}) {
        pointer(ui,{Down,20,15});
        CHECK(ui.captured());
        ui.route({kind});
        CHECK(!ui.captured());
        pointer(ui,{Up,50,15});
        update();
        auto& editor=*ui.snapshot().rows[0].editor;
        CHECK(editor.caret==editor.anchor);
    }
    pointer(ui,{Down,20,15});
    CHECK(ui.captured() && ui.editText({Compose,"ni"}) && !ui.captured());
    pointer(ui,{Down,40,15});
    CHECK(!ui.captured());
    update();
    CHECK(ui.focusedField()->editor->preedit=="ni");
    ui.route({Cancel});
    update();
    pointer(ui,{Down,20,15});
    CHECK(ui.captured() && ui.editText({Home}) && !ui.captured());
    update();
    pointer(ui,{Down,20,15});
    CHECK(ui.captured());
    ui.update(100,160);
    CHECK(!ui.captured());

    Graph nested;
    Column panel(nested,{0,0});
    panel.textField("other","Other");
    auto modal=panel.mount("modal",[](Graph& graph,Column& view){
        return graph.expose(view.textField("item","Item").value);
    });
    panel.update(200,160);
    pointer(panel,{Down,20,15});
    CHECK(panel.captured());
    panel.pushFocus(modal.scope);
    CHECK(!panel.captured());
    panel.update(200,160);
    pointer(panel,{Down,20,60});
    CHECK(panel.captured());
    panel.edit([&]{nested.unmount(modal.scope);});
    CHECK(!panel.captured());
    pointer(panel,{Up,80,15});
    CHECK(panel.update(200,160).rows.at(0).focused);
}

void invalidAndLifecycle() {
    Graph g;
    Column ui(g);
    reject([&]{ui.textField("invalid","bad","broken\n");});
    auto primary=ui.textField("primary","Primary","中文");
    auto child=ui.mount("modal",[](Graph& graph,Column& view) {
        return graph.expose(view.textField("other","Other").value);
    });
    auto first=ui.update(300,240).rows.at(0).id;
    CHECK(ui.focus(first));
    for (auto bad : {std::string("\xc0\xaf"),std::string("\xed\xa0\x80"),std::string("\xe4"),
                     std::string("a\0b",3),std::string("a\nb"),std::string("\xf4\x90\x80\x80")}) {
        reject([&]{ui.editText({Insert,bad});});
        reject([&]{ui.editText({Compose,bad});});
    }
    CHECK(!g.pending());
    CHECK(ui.editText({Compose,"zh"}));
    ui.pushFocus(child.scope);
    CHECK(!ui.focus(first) && ui.editText({Insert,"子"}));
    ui.update(300,240);
    CHECK(g.read(child.ports)=="子" && g.read(primary.value)=="中文");
    CHECK(ui.editText({Compose,"next"}));
    ui.edit([&]{g.unmount(child.scope);});
    CHECK(ui.update(300,240).rows[0].focused && ui.focusedField()->editor->preedit.empty());
    CHECK(ui.editText({Insert,"!"}));
    ui.update(300,240);
    CHECK(g.read(primary.value)=="中文!");
    CHECK(ui.editText({Compose,"ime"}));
    ui.update(0,240);
    CHECK(!ui.focusedField() && ui.update(300,240).rows[0].editor->preedit.empty());
}

void privateMetadata() {
    Search s;
    s.ui.record();
    s.update();
    s.ui.route({Tab});
    CHECK(s.ui.editText({Compose,"private"}));
    CHECK(s.ui.editText({Insert,"private"}));
    s.update();
    CHECK(s.g.stopRecording().find("private")==std::string::npos);
    CHECK(s.ui.inspect().find("private")==std::string::npos);
}

int main() try {
    segmentNavigation();
    segmentSeparators();
    composition();
    editing();
    singleLine();
    measuredViewport();
    fieldPreview();
    previewDrag();
    dragSelection();
    dragViewportAndCancellation();
    dragScroll();
    scrollMetrics();
    decodeScalars();
    validateRuns();
    scalarRanges();
    longComposition();
    scalarCountAfterReplacement();
    invalidAndLifecycle();
    privateMetadata();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
