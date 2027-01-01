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
void motion() {
    for (auto m:{Motion::Fade,Motion::Rise,Motion::Drop,Motion::SlideLeft,Motion::SlideRight,
                 Motion::Zoom,Motion::Pop,Motion::Bounce,Motion::Shake,Motion::Lift,Motion::Press,
                 Motion::Pulse,Motion::Float,Motion::Wipe,Motion::Underline,Motion::Grow}) {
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
    motion();
    launcher(code);
    replay(code);
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
