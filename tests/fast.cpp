#include <tessel/fast.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>

using namespace tessel;
using namespace tessel::fast;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)

namespace {
void malformed() {
    for (auto part:{
        "theme T { Ink=#222222, Ink=#333333 }; Text a=new(0,0,1,1);",
        "theme T { Fake=#000000 }; Text a=new(0,0,1,1);",
        R"(theme T {}; Button b=new(0,0,5,5){Text="b"}; wire b.Click=>Theme.Set(Bad);)",
        "Text a=new(0,0,1,1); layout P(400,200,200) { b=new(2,2,1,1); };",
        "Text a=new(0,0,1,1); layout P(400,200,200) { a=new(2,2,1,1); a=new(2,2,1,1); };",
        "Text a=new(0,0,1,1); layout P(400,20,20) { grid(0,0,5,9,2,5){a}; };",
        "Text a=new(0,0,1,1); layout P(400,20,20) { if(m.Visible){ a=new(0,0,1,1); } };",
        "Text a=new(0,0,1,1); layout P(400,20,20,Inherit) { a=new(0,0,1,1); };",
        "Text a=new(0,0,1,1); layout P(10,20,20){a=new(0,0,1,1);}; layout Q(10,20,20){a=new(0,0,1,1);};",
        "percent load=101; Text a=new(0,0,1,1);",
        "percent load=4; Text a=new(0,0,1,1){ Visible=load==101 };",
        "int load=4; Progress a=new(0,0,1,1){ Value=load };",
        "Progress a=new(0,0,1,1){ Change=Crossfade(20) };",
        "Image a=new(0,0,1,1){ Change=Smooth(20) };",
        "SearchBox a=new(0,0,1,1);",
        R"(SearchBox a=new(0,0,5,5){Text="q"}; event Go; wire a.Click=>Go;)",
        R"(SearchBox a=new(0,0,5,5){Text="q"}; Text b=new(0,0,5,5){ EmptyFor=a };)",
        R"(Text a=new(0,0,5,5){Text="q",Filter=a};)",
        R"(sprite s=new("sheet",0,0,1,1,#ffffff,65); Image a=new(0,0,1,1){Image="s"};)",
        "Text a=new(0,0,1,1); wire a.Click=>x;",
        "Text a=new(0,0,1,1){ Size=\"12\" };",
        "Text a=new(0,0,1,1){ Enter=Rise(0) };",
        "Text a=new(0,0,1,1){ Size=10, Size=12 };",
        "Image a=new(0,0,1,1){ Image=\"missing\" };",
        "Image a=new(0,0,1,1){ Image=unknown[0] };",
        "Button a=new(0,0,1,1);",
        "Button a=new(0,0,1,1){ Text=\"go\" }; int n=0; wire a.Click=>n;",
        "Button a=new(0,0,1,1){ Text=\"go\" }; event n; wire a.Click=>n.Set(0);",
        "Text a=new(0,0,1,1){ Text=\"bad\\n\" };",
        "Text a=new(0,0,1,1){ Text=\"\xc0\x81\" };",
        "Text a=new(0,0,20,200);",
        "layout A(100,100,100,OrHeight(0)) {}",
        "layout A(100,100,100,OrHeight(16385)) {}",
        "int a=0; Text a=new(0,0,1,1);",
        "int i=1; string[] t=[\"only\"]; Text a=new(0,0,1,1){ Text=t[i] };",
        "int i=0; string[] t=[\"only\"]; Button a=new(0,0,1,1){ Text=t[i] }; wire a.Click=>i.Next(2);",
        "int i=0; Button a=new(0,0,1,1){ Text=\"ok\" }; wire a.Click=>i.Next(0);",
        "Text a=new(0,0,1,1){ Ink=#ff000g };",
        "Text a=new(0,0,1,1){ Text=\"unterminated };"
    }) {
        try { Scene scene(std::string("view T(100,100) {\n")+part+"\n}"); }
        catch (const std::invalid_argument& ex) {
            CHECK(std::string_view(ex.what()).starts_with("Fast "));
            continue;
        }
        throw std::runtime_error(std::string("accepted invalid source: ")+part);
    }
}
void resetWires() {
    for (auto wire:{
        "wire id => id.Reset;",
        "wire id => saved.Reset; wire saved => other.Reset; wire other => id.Reset;",
        "wire id => saved.Reset; wire other => saved.Reset;",
        "wire (id,id) => saved.Reset;",
        "wire (id,missing) => saved.Reset;",
        "wire (id,save.Click) => saved.Reset;",
        "wire data.Key => saved.Reset;",
        "wire list.Bound => saved.Reset;",
        "wire list.Selected => saved.Reset;",
        "wire save.Click => saved.Reset;",
        "wire id => save.Reset;",
        "wire id => saved.Set(1);",
        "wire (a,b,c,d,e,f,g,h,id) => saved.Reset;"
    }) {
        try {
            Scene s(std::string(R"(view Test(200,100) {
                int id=0; int saved=0; int other=1;
                int a=0; int b=0; int c=0; int d=0; int e=0; int f=0; int g=0; int h=0;
                source data;
                ListView list=new(0,0,100,100){Items=data};
                Button save=new(110,0,80,50){Text="Save"};
            )")+wire+"}");
        } catch (const std::invalid_argument& ex) {
            CHECK(std::string_view(ex.what()).starts_with("Fast "));
            continue;
        }
        throw std::runtime_error(std::string("accepted invalid reset: ")+wire);
    }
    Scene s(R"(view Test(300,80) {
        int id=0; int saved=4; int detail=2; percent load=50;
        Button swap=new(0,0,90,80){Text="Swap"};
        Button save=new(100,0,90,80){Text="Save"};
        Button more=new(200,0,90,80){Text="More"};
        wire swap.Click=>id.Next(2);
        wire save.Click=>saved.Set(1);
        wire more.Click=>detail.Next(4);
        wire saved=>detail.Reset;
        wire (id,load)=>saved.Reset;
    })");
    auto& ui=s.column();
    auto& g=s.graph();
    auto frame=[&]{ui.update(300,80);};
    auto value=[&](auto name){return g.read(s.state(name));};
    frame();
    CHECK(value("saved")==4 && value("detail")==2);
    CHECK(ui.invoke("save")); frame();
    CHECK(ui.invoke("more")); frame();
    CHECK(value("saved")==1 && value("detail")==3);
    // Only the final tuple matters. A round trip in one batch is a no-op.
    CHECK(ui.invoke("swap") && ui.invoke("swap")); frame();
    CHECK(value("id")==0 && value("saved")==1 && value("detail")==3);
    // A changed key wins over actions in the same batch, in either order.
    CHECK(ui.invoke("swap") && ui.invoke("save")); frame();
    CHECK(value("saved")==4 && value("detail")==2);
    CHECK(ui.invoke("save") && ui.invoke("swap")); frame();
    CHECK(value("saved")==4 && !ui.pending());
    CHECK(ui.invoke("save")); frame();
    s.setProgress("load",51); frame();
    CHECK(value("saved")==4 && !ui.pending());
}
void motion() {
    for (auto m:{Motion::Fade,Motion::Rise,Motion::Drop,Motion::SlideLeft,Motion::SlideRight,
                 Motion::Zoom,Motion::Pop,Motion::Bounce,Motion::Shake,Motion::Lift,Motion::Press,
                 Motion::Pulse,Motion::Float,Motion::Wipe,Motion::Underline,Motion::Grow,
                 Motion::Spring,Motion::Glide,Motion::ZoomOut,Motion::Smooth,Motion::Crossfade}) {
        for (float t:{-1.f,0.f,.25f,.5f,.8f,1.f,1.1f}) {
            auto p=evaluate(m,t);
            CHECK(std::isfinite(p.x+p.y+p.scale) && p.scale>0 && p.opacity>=0 && p.opacity<=1);
        }
    }
    Scene scene(R"(view Timing(200,100) {
        Button click=new(20,20,100,45){ Text="go", Enter=Rise(200,100), Hover=Lift(100) };
    })");
    auto& ui=scene.column();
    ui.update(200,100);
    auto hidden=scene.sample(0);
    CHECK(hidden.animating && hidden.commands.size()==1);
    CHECK(scene.sample(99).commands.size()==1);
    auto part=scene.sample(160);
    CHECK(part.animating && part.commands.size()==3);
    CHECK(part.commands[1].bounds.y>20 && part.commands[1].opacity<1);
    auto stable=scene.sample(300);
    CHECK(!stable.animating && stable.commands[1].bounds.y==20);
    ui.route({InputKind::Move,25,24}); ui.update(200,100);
    CHECK(scene.sample(310).animating);
    auto midpoint=scene.sample(360).commands[1].bounds.y;
    CHECK(midpoint<20 && midpoint>14);
    ui.route({InputKind::Leave}); ui.update(200,100);
    CHECK(scene.sample(360).commands[1].bounds.y==midpoint);
    CHECK(!scene.sample(460).animating);
    CHECK(stable.commands[1].bounds.y==20);
    bool rejected=false;
    try { scene.sample(1); } catch (const std::invalid_argument&) { rejected=true; }
    CHECK(rejected);
}
const RowSnapshot& row(const Column& ui,std::string_view key) {
    auto& rows=ui.snapshot().rows;
    auto it=std::ranges::find(rows,key,&RowSnapshot::key);
    if (it==rows.end()) throw std::runtime_error("missing row");
    return *it;
}
void launcher(const std::string& code) {
    Scene scene(code);
    auto& ui=scene.column();
    auto& g=scene.graph();
    int launches=0;
    g.wire(scene.event("Launch"),g.effect<Unit>("hostLaunch",[&](Unit){ ++launches; }));
    ui.update(1080,675);
    CHECK(row(ui,"launch").bounds.x==42);
    auto first=scene.sample(0,true);
    CHECK(!first.animating && first.commands.size()>100);
    auto out=svg(first,{{"sheet","A&B.png"}});
    CHECK(out.find("A&amp;B.png")!=std::string::npos && out.find("Minecraft")!=std::string::npos);
    g.set(scene.text("runtime"),std::string("Java 25"));
    ui.update(1080,675);
    CHECK(row(ui,"java").text=="Java 25" && out.find("Java 21")!=std::string::npos);
    CHECK(ui.invoke("cherry") && ui.invoke("current"));
    ui.update(1080,675);
    CHECK(g.read(scene.state("profile"))==2);
    CHECK(row(ui,"current").name=="机械工坊");
    CHECK(row(ui,"workshop").selected==true && row(ui,"alpine").selected==false);
    ui.route({InputKind::Tab}); ui.update(1080,675);
    CHECK(!row(ui,"workshop").focused && row(ui,"workshop").selected==true);
    CHECK(ui.inspect(true).find(R"("selected":1)")!=std::string::npos);
    CHECK(row(ui,"engine").text.ends_with("Forge"));
    ui.route({InputKind::Down,55,400});
    ui.route({InputKind::Up,55,400});
    ui.update(1080,675);
    CHECK(launches==1 && row(ui,"ready").text=="请求已发");
    CHECK(ui.invoke("previous")); ui.update(1080,675);
    CHECK(g.read(scene.state("slide"))==2);
    CHECK(scene.sample(1000).animating);
    CHECK(!scene.sample(1700).animating);
    CHECK(ui.invoke("preferences")); ui.update(1080,675);
    CHECK(!ui.invoke("launch") && ui.invoke("silent"));
    ui.update(1080,675);
    CHECK(g.read(scene.state("quiet"))==1);
    CHECK(ui.invoke("home")); ui.update(1080,800);
    CHECK(!ui.invoke("silent") && row(ui,"launch").bounds.y==449);
    CHECK(svg(first,{{"sheet","A&B.png"}})==out);
}
void adaptive(const std::string& code) {
    Scene s(code);
    auto& g=s.graph();
    auto& ui=s.column();
    auto submits=g.counter("submitted");
    g.wire(s.event("Search"),submits.inc);
    ui.update(1024,810);
    auto id=row(ui,"search").id;
    CHECK(s.layout()=="Desktop" && s.theme()=="Light");
    auto first=s.sample(0,true);
    CHECK(first.commands.front().color==0xf7f7f5);
    auto passes=ui.stats().layoutPasses;
    s.setTheme("Dark");
    ui.update(1024,810);
    CHECK(s.theme()=="Dark" && s.sample(0,true).commands.front().color==0x17181b);
    CHECK(first.commands.front().color==0xf7f7f5 && ui.stats().layoutPasses==passes);
    ui.update(1023,810);
    CHECK(s.layout()=="Compact");
    ui.update(420,810);
    CHECK(s.layout()=="Phone" && row(ui,"launch").bounds.w==249);
    CHECK(row(ui,"workshop").canFocus() && !ui.focus(id));
    CHECK(ui.invoke("library"));
    ui.update(420,810);
    CHECK(!ui.invoke("workshop") && ui.focusSearch());
    CHECK(ui.editText({EditKind::Compose,"樱",1,0}));
    ui.update(420,810);
    CHECK(!ui.focusSearch());
    CHECK(g.read(s.text("search")).empty() && row(ui,"pickAlpine").canFocus());
    auto preedit=s.sample(1,true);
    CHECK(std::ranges::any_of(preedit.commands,[](const auto& cmd) {
        return cmd.face==Face::Field && cmd.text=="樱" && cmd.color==0xf7f7f2;
    }));
    CHECK(ui.editText({EditKind::Insert,"樱"}));
    ui.update(420,810);
    CHECK(!ui.invoke("pickAlpine") && row(ui,"pickCherry").bounds.y==509);
    CHECK(row(ui,"empty").bounds.h==0 && row(ui,"search").focused);
    ui.route({InputKind::Enter});
    ui.update(420,810);
    CHECK(g.read(submits.value)==1);
    CHECK(ui.editText({EditKind::SelectAll}) && ui.editText({EditKind::Insert,"missing"}));
    ui.update(420,810);
    CHECK(row(ui,"empty").bounds.h>0 && !ui.invoke("pickCherry"));
    CHECK(ui.editText({EditKind::SelectAll}) && ui.editText({EditKind::Insert,"foRGe"}));
    ui.update(850,570);
    CHECK(row(ui,"search").id==id && row(ui,"search").focused && row(ui,"search").text=="foRGe");
    CHECK(row(ui,"pickWorkshop").bounds.y==230 && !ui.invoke("pickCherry"));
    CHECK(row(ui,"empty").bounds.h==0 && row(ui,"workshop").canFocus());
    ui.route({InputKind::Down,100,250});
    ui.route({InputKind::Up,100,250});
    ui.update(420,810);
    CHECK(!ui.focusSearch() && !ui.focus(id) && g.read(s.state("profile"))==2 && row(ui,"current").name=="机械工坊");
    CHECK(ui.invoke("preferences"));
    ui.update(420,810);
    CHECK(row(ui,"themeMode").selected==true);
    s.setTheme("Light");
    CHECK(ui.invoke("themeMode"));
    ui.update(420,810);
    CHECK(s.theme()=="Dark"); // host request and click retained their order
    CHECK(ui.invoke("themeMode"));
    ui.update(420,810);
    CHECK(s.theme()=="Light" && g.read(s.state("profile"))==2);
    CHECK(ui.invoke("store"));
    ui.update(420,810);
    CHECK(row(ui,"percentLabel").text=="62%" && row(ui,"loading").bounds.h>0);
    CHECK(s.sample(3600).animating && !s.sample(3600,true).animating);
    CHECK(ui.invoke("details"));
    ui.update(420,810);
    CHECK(!row(ui,"transfer").bounds.h && !row(ui,"loading").bounds.h);
    CHECK(ui.invoke("details"));
    s.setProgress("download",100);
    ui.update(420,810);
    CHECK(row(ui,"percentLabel").text=="100%" && row(ui,"finished").bounds.h>0);
    CHECK(!row(ui,"loading").bounds.h && !row(ui,"skeleton").bounds.h);
    s.sample(3700);
    CHECK(!s.sample(4800).animating);
    for (int i=0;i<4;++i) {
        bool rejected=false;
        try {
            if (!i) s.setTheme("neon");
            else s.setProgress(i==1?"page":"download",i==1 ? 25 : i==2 ? 101 : -1);
        } catch (const std::invalid_argument&) { rejected=true; }
        CHECK(rejected);
    }
}
void geometry(const std::string& code) {
    Scene s(code);
    auto& ui=s.column();
    ui.update(1337,543);
    CHECK(s.layout()=="Compact" && row(ui,"launch").bounds.h>=44);
    ui.update(1337,620);
    CHECK(s.layout()=="Compact");
    ui.update(1337,621);
    CHECK(s.layout()=="Desktop");
    ui.update(320,560);
    CHECK(s.layout()=="Phone");
    for (auto [w,h]:{std::pair{320,640},{390,844},{420,810},{600,720},{700,900},
                       {617,1337},{850,570},{900,620},{1023,760},{1023,1023},{1024,820},
                       {1337,543},{1337,617},{1440,900},{2160,1350}}) {
        ui.update(w,h);
        for (auto page:{"home","library","store","preferences"}) {
            CHECK(ui.invoke(page));
            const auto& rows=ui.update(w,h).rows;
            for (const auto& a:rows) {
                auto r=a.bounds;
                CHECK(r.x>=0 && r.y>=0 && r.x+r.w<=w+.001f && r.y+r.h<=h+.001f);
                if (!a.canFocus()) continue;
                for (const auto& b:rows) {
                    if (b.id<=a.id || !b.canFocus()) continue;
                    auto t=b.bounds;
                    if (r.x+r.w>t.x+.01f && t.x+t.w>r.x+.01f && r.y+r.h>t.y+.01f && t.y+t.h>r.y+.01f)
                        throw std::runtime_error(s.layout()+": overlapping targets "+a.key+" "+b.key);
                }
            }
        }
    }
}
void transitions() {
    Scene s(R"(view Tracks(400,180) {
        theme Day { Ink=#112233, Accent=#123456 };
        theme Night { Ink=#668899 };
        int i=0;
        percent load=20;
        sprite a=new("atlas",0,0,10,10,#ffffff,6);
        sprite b=new("atlas",10,0,10,10);
        string[] photos=["a","b"];
        Image photo=new(0,10,30,30){ Image=photos[i], Change=Crossfade(100) };
        Progress bar=new(0,50,100,12){ Value=load, Change=Smooth(200) };
        Button next=new(0,100,110,50){ Text="Next" };
        wire next.Click=>i.Next(2);
        wire next.Click=>Theme.Set(Night);
        layout Smaller(390,200,180) {
            photo=new(170,10,30,30,Right);
            bar=new(0,50,100,12,Stretch);
            next=new(0,100,110,50,Left);
        };
    })");
    auto& ui=s.column();
    ui.update(350,180);
    CHECK(row(ui,"bar").bounds.w==250 && row(ui,"photo").bounds.x==320 && row(ui,"next").bounds.x==0);
    ui.update(400,180);
    auto width=[](const Picture& p) {
        for (auto& cmd:p.commands) if (cmd.bounds.y==50 && cmd.color==0xffe41c) return cmd.bounds.w;
        throw std::runtime_error("progress missing");
    };
    auto start=s.sample(0);
    CHECK(start.commands[1].sprite.key==0xffffff && start.commands[1].sprite.tolerance==6);
    CHECK(start.commands[3].color==0x123456 && !start.animating);
    s.setProgress("load",80);
    CHECK(ui.invoke("next"));
    ui.update(400,180);
    CHECK(width(s.sample(10))==20);
    auto mid=s.sample(60);
    CHECK(mid.animating && mid.commands[1].opacity==.5f && mid.commands[2].opacity==.5f);
    CHECK(mid.commands[1].sprite.source.x==0 && mid.commands[2].sprite.source.x==10);
    CHECK(width(s.sample(110))==50);
    s.setProgress("load",10);
    ui.update(400,180);
    CHECK(width(s.sample(110))==50);
    auto end=s.sample(310);
    CHECK(width(end)==10 && !end.animating && end.commands[1].sprite.source.x==10);
    CHECK(ui.invoke("next"));
    ui.update(400,180);
    auto reduced=s.sample(320,true);
    CHECK(!reduced.animating && reduced.commands[1].sprite.source.x==0 && !s.sample(330).animating);
}
void replayAdaptive(const std::string& code) {
    Scene first(code), second(code);
    auto& ui=first.column();
    ui.record(true);
    ui.update(420,810);
    first.setTheme("Dark");
    first.setProgress("download",81);
    CHECK(ui.invoke("library"));
    ui.update(420,810);
    CHECK(ui.focus(row(ui,"search").id));
    CHECK(ui.editText({EditKind::Insert,"原版"}));
    ui.update(850,570);
    second.column().replay(first.graph().stopRecording());
    CHECK(second.layout()=="Compact" && second.theme()=="Dark");
    CHECK(second.graph().read(second.state("download"))==81);
    CHECK(svg(first.sample(1200,true))==svg(second.sample(1200,true)));
}
void replay(const std::string& code) {
    Scene a(code), b(code);
    auto& ui=a.column();
    ui.record(true);
    ui.update(1200,750);
    ui.route({InputKind::Tab});
    ui.route({InputKind::Tab});
    ui.route({InputKind::Enter});
    ui.update(1200,750);
    CHECK(a.graph().read(a.state("page"))==1);
    CHECK(ui.invoke("workshop")); ui.update(1200,750);
    b.column().replay(a.graph().stopRecording());
    CHECK(b.graph().read(b.state("profile"))==2);
    CHECK(svg(a.sample(1000,true))==svg(b.sample(1000,true)));
}
}
int main(int argc,char** argv) try {
    CHECK(argc==2);
    std::ifstream file(argv[1],std::ios::binary);
    const std::string code{std::istreambuf_iterator<char>(file),{}};
    malformed();
    resetWires();
    motion();
    launcher(code);
    replay(code);
    adaptive(code);
    geometry(code);
    transitions();
    replayAdaptive(code);
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
