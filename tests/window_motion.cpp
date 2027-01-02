#include "native_test.hpp"
#include <fstream>
#include <iostream>

using namespace tessel;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__)+": "+#x); } while (false)

namespace {
struct Probe {
    fast::Scene& scene;
    int step=0;
    std::int64_t value(const char* key) const { return scene.graph().read(scene.state(key)); }
};

bool gallery(Frame,const Snapshot&,void* data) {
    auto& t=*static_cast<Probe*>(data);
    auto& ui=t.scene.column();
    auto delay=t.scene.nextFrameDelay();
    switch (t.step) {
    case 0:
        CHECK(ui.invoke("replay"));
        break;
    case 1:
        CHECK(t.value("hidden")==1);
        if (delay>=0) return false; // Let the independent rule finish.
        CHECK(ui.invoke("replay"));
        break;
    case 2:
        CHECK(t.value("hidden")==0 && delay==0);
        break;
    case 3:
        if (delay>=0) return false;
        CHECK(!ui.pending());
        ++t.step;
        return true;
    }
    ++t.step;
    return false;
}

bool timers(Frame,const Snapshot&,void* data) {
    auto& t=*static_cast<Probe*>(data);
    auto delay=t.scene.nextFrameDelay();
    switch (t.step) {
    case 0:
        CHECK(delay==-1 && t.scene.column().invoke("start"));
        break;
    case 1:
        CHECK(t.value("inbox.Showing")==1 && delay==350);
        break;
    case 2:
        // No injected exposure or input. Both the earlier toast deadline
        // and the later entry must finish, even if the OS wakes us late.
        if (t.value("inbox.Showing") || delay>=0) return false;
        t.scene.notify("Idle");
        break;
    case 3:
        CHECK(t.value("inbox.Showing")==1 && delay==-1);
        break;
    case 4:
        if (t.value("inbox.Showing")) return false;
        CHECK(t.scene.notifications().size()==2 && delay==-1);
        ++t.step;
        return true;
    }
    ++t.step;
    return false;
}
}

int main(int argc,char** argv) try {
    CHECK(argc==3);
    std::ifstream file(argv[1],std::ios::binary);
    CHECK(file);
    fast::Options options;
    options.font=argv[2];
    fast::Scene motion(std::string{std::istreambuf_iterator<char>(file),{}});
    Probe first{motion};
    fast::runProbed(motion,1080,660,options,gallery,&first);
    CHECK(first.step==4);

    fast::Scene wake(R"(view Timers(500,230) {
        int ready=0;
        notifications inbox(2,150);
        Button start=new(12,12,150,54){Text="Start"};
        Badge result=new(12,82,300,56){Text="Done",Visible=ready==1,Enter=Fade(100,350)};
        Toast note=new(12,152,300,56){Text=inbox.Message,Visible=inbox.Showing};
        wire start.Click=>ready.Set(1);
        wire start.Click=>inbox.Post("Running");
    })");
    Probe second{wake};
    fast::runProbed(wake,500,230,options,timers,&second);
    CHECK(second.step==5);
    std::cout<<"Motion replay, delayed entry and idle notifications passed\n";
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
