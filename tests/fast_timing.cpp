#include <tessel/fast.hpp>
#include <fstream>
#include <iostream>

using namespace tessel;
using namespace tessel::fast;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__)+": "+#x); } while (false)

namespace {
Picture sample(Scene& s,std::uint64_t now,int delay,bool reduced=false) {
    auto pic=s.sample(now,reduced);
    CHECK(pic.animating==(delay>=0));
    if (s.nextFrameDelay()!=delay)
        throw std::runtime_error("At "+std::to_string(now)+" ms expected delay "+
            std::to_string(delay)+", got "+std::to_string(s.nextFrameDelay()));
    return pic;
}

void gallery(const std::string& source) {
    Scene s(source);
    auto& ui=s.column();
    ui.update(1080,660);
    CHECK(s.nextFrameDelay()==-1);
    sample(s,0,0);
    // Snap while the first card is fading and the last is still delayed.
    auto visible=svg(sample(s,40,-1,true));
    CHECK(visible.find("Bounce")!=std::string::npos);
    CHECK(svg(sample(s,41,-1))==visible);
    CHECK(ui.invoke("replay")); ui.update(1080,660);
    CHECK(svg(sample(s,42,-1)).find("Bounce")==std::string::npos);
    CHECK(ui.invoke("replay")); ui.update(1080,660);
    CHECK(svg(sample(s,50,0)).find("Bounce")==std::string::npos);
    CHECK(svg(sample(s,540,0)).find("Bounce")!=std::string::npos);
    sample(s,1749,0);
    sample(s,1750,-1);
}

void entry() {
    Scene s(R"(view Doors(320,160) {
        Button late=new(0,0,150,60){Text="Late",Enter=Rise(200,800),Hover=Lift(120)};
        Text early=new(0,80,150,60){Text="Early",Enter=Fade(100,200)};
    })");
    auto& ui=s.column();
    ui.update(320,160);
    CHECK(sample(s,0,200).commands.size()==1);
    // Hover must not repaint a button still hidden by its entry delay.
    ui.route({InputKind::Move,60,35}); ui.update(320,160);
    sample(s,10,190);
    sample(s,199,1);
    sample(s,200,0);
    sample(s,300,500);
    sample(s,800,0);
    sample(s,1000,-1);
    CHECK(!s.sampleMeasured(1001,false,{}).animating && s.nextFrameDelay()==-1);
    ui.route({InputKind::Leave}); ui.update(320,160);
    sample(s,1100,0);
    sample(s,1220,-1);
}

void changes() {
    Scene s(R"(view Changes(400,180) {
        percent load=20;
        int i=0;
        sprite a=new("atlas",0,0,10,10);
        sprite b=new("atlas",10,0,10,10);
        string[] photos=["a","b"];
        Image photo=new(0,10,30,30){Image=photos[i],Change=Crossfade(100,250)};
        Progress bar=new(0,50,100,12){Value=load,Change=Smooth(100,500)};
        Button next=new(0,100,110,50){Text="Next",Hover=Lift(50,100)};
        wire next.Click=>i.Next(2);
    })");
    auto& ui=s.column();
    ui.update(400,180);
    sample(s,0,-1);
    s.setProgress("load",90);
    CHECK(ui.invoke("next"));
    ui.route({InputKind::Move,60,120}); ui.update(400,180);
    sample(s,10,100);
    sample(s,110,0);
    sample(s,160,100);
    sample(s,260,0);
    sample(s,360,150);
    sample(s,510,0);
    sample(s,610,-1);
    // Reversing before a delayed track starts cancels that wakeup.
    ui.route({InputKind::Leave}); ui.update(400,180);
    sample(s,620,100);
    ui.route({InputKind::Move,60,120}); ui.update(400,180);
    sample(s,621,-1);
    s.setProgress("load",50); ui.update(400,180);
    sample(s,UINT64_MAX-200,500);
    sample(s,UINT64_MAX,300);
    sample(s,UINT64_MAX,-1,true);
}
}

int main(int argc,char** argv) try {
    CHECK(argc==2);
    std::ifstream file(argv[1],std::ios::binary);
    CHECK(file);
    gallery(std::string{std::istreambuf_iterator<char>(file),{}});
    entry();
    changes();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
