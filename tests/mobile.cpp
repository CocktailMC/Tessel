#include "native_test.hpp"
#include "renderer.hpp"
#include "window.hpp"
#include <tessel/fast.hpp>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <string_view>

using namespace tessel;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__)+": "+#x); } while (false)
namespace {
struct Probe {
    fast::Scene& scene;
    bool reflow;
    int step=0;
    ct_rect origin{};
    int ink=0,area=0;
    Uint64 sampleTime=0;
    std::int64_t toast=0;
};
SDL_Window* onlyWindow() {
    int count=0;
    auto windows=SDL_GetWindows(&count);
    auto win=count==1 ? windows[0] : nullptr;
    SDL_free(windows);
    CHECK(win);
    return win;
}
void resizeWindow(int width,int height) {
    auto win=onlyWindow();
    if (SDL_GetWindowFlags(win)&SDL_WINDOW_MAXIMIZED)
        CHECK(SDL_RestoreWindow(win) && SDL_SyncWindow(win));
    CHECK(SDL_SetWindowSize(win,width,height) && SDL_SyncWindow(win));
    int w,h;
    CHECK(SDL_GetWindowSize(win,&w,&h));
    if (w!=width || h!=height)
        throw std::runtime_error("Window manager returned "+std::to_string(w)+"x"+std::to_string(h)+
            " instead of "+std::to_string(width)+"x"+std::to_string(height));
}
ListModel catalog(std::uint32_t base) {
    std::vector<ListItem> rows;
    for (std::uint32_t i=1;i<=50;++i)
        rows.push_back({base+i,(i%2 ? "其他" : "示例")+std::to_string(i)});
    return ListModel(std::move(rows));
}
bool probe(Frame f,const Snapshot& view,void* data) {
    auto& test=*static_cast<Probe*>(data);
    test.sampleTime=SDL_GetTicks(); // Never sample earlier than the native player.
    auto& scene=test.scene;
    auto& ui=scene.column();
    auto value=[&](const char* key){return scene.graph().read(scene.state(key));};
    auto rect=[&](const char* key) {
        auto it=std::ranges::find(view.rows,key,&RowSnapshot::key);
        CHECK(it!=view.rows.end() && it->canFocus());
        return it->bounds;
    };
    auto probeTab=[&] {
        // The active tab has dark lettering on light paper. Read the physical
        // pixels after layout, independently of the input coordinate mapping.
        int w,h;
        CHECK(SDL_GetWindowSizeInPixels(onlyWindow(),&w,&h));
        auto r=rect("library");
        SDL_Rect pixels{int(r.x*w/view.width),int(r.y*h/view.height),
                        int(r.w*w/view.width),int(r.h*h/view.height)};
        test.area=pixels.w*pixels.h;
        test.ink=0;
        probeInk(f.raw,pixels,&test.ink);
    };
    auto checkTab=[&] {
        std::cout<<scene.layout()<<" "<<view.width<<"x"<<view.height<<" tab ink "
                 <<test.ink<<"/"<<test.area<<std::endl;
        CHECK(test.ink>10 && test.ink<test.area/2);
    };
    auto finger=[&](SDL_EventType type,ct_rect b,float dy=0,SDL_FingerID id=1) {
        SDL_Event e{};
        e.type=type;
        e.tfinger.touchID=42;
        e.tfinger.fingerID=id;
        e.tfinger.x=(b.x+b.w/2)/view.width;
        e.tfinger.y=(b.y+b.h/2+dy)/view.height;
        CHECK(SDL_PushEvent(&e));
    };
    auto window=[](SDL_EventType type) {
        SDL_Event e{};
        e.type=type;
        CHECK(SDL_PushEvent(&e));
    };
    auto startDrag=[&](const char* key) {
        test.origin=rect(key);
        finger(SDL_EVENT_FINGER_DOWN,test.origin);
        finger(SDL_EVENT_FINGER_MOTION,test.origin,-1.25f*test.origin.h);
    };
    auto finishDrag=[&] {
        finger(SDL_EVENT_FINGER_MOTION,test.origin,-2.5f*test.origin.h);
        finger(SDL_EVENT_FINGER_UP,test.origin,-2.5f*test.origin.h);
    };
    switch (++test.step) {
    case 1: case 2:
        // Give the compositor time to configure a maximized Wayland surface.
        if (test.reflow && test.step==2) resizeWindow(420,810);
        window(SDL_EVENT_WINDOW_EXPOSED);
        break;
    case 3: {
        std::cout<<f.backend()<<" "<<view.width<<"x"<<view.height<<" density="
                 <<detail::pixelDensity(f.raw)<<" "<<scene.layout()<<std::endl;
        if (test.reflow) CHECK(view.width==420 && view.height==810 && scene.layout()=="Phone");
        if (view.width>1023 && view.height<=620) CHECK(scene.layout()=="Compact");
        if (test.reflow) probeTab();
        auto r=rect("instances/3");
        finger(SDL_EVENT_FINGER_DOWN,r);
        finger(SDL_EVENT_FINGER_MOTION,r,-r.h*1.3f);
        finger(SDL_EVENT_FINGER_UP,r,-r.h*2.2f);
        break;
    }
    case 4: {
        if (test.reflow) checkTab();
        CHECK(scene.page()=="Library" && value("instances.First")==2 && value("instances.Key")==-1);
        CHECK(!ui.captured());
        auto r=rect("instances/4");
        finger(SDL_EVENT_FINGER_DOWN,r);
        finger(SDL_EVENT_FINGER_DOWN,r,0,2);
        finger(SDL_EVENT_FINGER_UP,r,0,2);
        break;
    }
    case 5: {
        CHECK(ui.captured());
        auto r=rect("instances/4");
        finger(SDL_EVENT_FINGER_CANCELED,r);
        finger(SDL_EVENT_FINGER_UP,r);
        // Dragging inside one row is not a tap.
        finger(SDL_EVENT_FINGER_DOWN,r);
        finger(SDL_EVENT_FINGER_UP,r,12);
        break;
    }
    case 6: {
        CHECK(!ui.captured() && value("instances.Key")==-1);
        auto r=rect("instances/4");
        finger(SDL_EVENT_FINGER_DOWN,r);
        finger(SDL_EVENT_FINGER_UP,r,2);
        break;
    }
    case 7: {
        CHECK(scene.page()=="Home" && value("instances.Key")==4);
        auto r=rect("playLocal");
        finger(SDL_EVENT_FINGER_DOWN,r);
        window(SDL_EVENT_WINDOW_RESIZED);
        finger(SDL_EVENT_FINGER_UP,r);
        break;
    }
    case 8: {
        CHECK(scene.notifications().empty() && !ui.captured());
        auto r=rect("playLocal");
        finger(SDL_EVENT_FINGER_DOWN,r);
        finger(SDL_EVENT_FINGER_UP,r);
        for (auto type:{SDL_EVENT_MOUSE_BUTTON_DOWN,SDL_EVENT_MOUSE_BUTTON_UP}) {
            SDL_Event e{};
            e.type=type;
            e.button.which=SDL_TOUCH_MOUSEID;
            e.button.button=SDL_BUTTON_LEFT;
            e.button.x=r.x+r.w/2;
            e.button.y=r.y+r.h/2;
            CHECK(SDL_PushEvent(&e));
        }
        break;
    }
    case 9:
        CHECK(scene.notifications().size()==1 && scene.notifications().front().text=="启动请求已发出 · 示例4");
        scene.navigate("Library");
        scene.setItems("catalog",catalog(100));
        break;
    case 10:
        startDrag("instances/102");
        break;
    case 11:
        CHECK(value("instances.First")==1 && !ui.captured());
        finger(SDL_EVENT_FINGER_MOTION,test.origin,-2.5f*test.origin.h);
        break;
    case 12:
        CHECK(value("instances.First")==2);
        CHECK(std::ranges::find(view.rows,"instances/102",&RowSnapshot::key)==view.rows.end());
        finger(SDL_EVENT_FINGER_MOTION,test.origin,.25f*test.origin.h);
        break;
    case 13:
        CHECK(value("instances.First")==0 && value("instances.NoSelection"));
        finger(SDL_EVENT_FINGER_MOTION,test.origin,-1.25f*test.origin.h);
        break;
    case 14:
        CHECK(value("instances.First")==1);
        // A new model has the same size and the same list key.
        scene.setItems("catalog",catalog(200));
        break;
    case 15:
        CHECK(value("instances.First")==0);
        finishDrag();
        break;
    case 16:
        CHECK(value("instances.First")==0 && value("instances.NoSelection"));
        startDrag("instances/203");
        break;
    case 17:
        CHECK(value("instances.First")==1 && ui.invoke("identity"));
        break;
    case 18:
        CHECK(scene.activeLayer()=="accountMenu" && ui.invoke("changeUser"));
        break;
    case 19:
        CHECK(scene.activeLayer()=="switchPrompt" && ui.invoke("cancelSwitch"));
        break;
    case 20:
        CHECK(scene.activeLayer()=="accountMenu" && ui.invoke("closeAccount"));
        break;
    case 21:
        CHECK(scene.activeLayer().empty() && value("instances.First")==1);
        // No finger event was delivered while the modal was open.
        finishDrag();
        break;
    case 22:
        CHECK(value("instances.First")==1 && !ui.captured());
        startDrag("instances/204");
        break;
    case 23:
        CHECK(value("instances.First")==2 && ui.focusSearch());
        CHECK(ui.editText({EditKind::Insert,"示例"}));
        break;
    case 24:
        CHECK(value("instances.Count")==25 && value("instances.First")==0);
        finishDrag();
        break;
    case 25:
        CHECK(value("instances.First")==0 && scene.page()=="Library");
        test.origin=rect("instances/206");
        finger(SDL_EVENT_FINGER_DOWN,test.origin);
        break;
    case 26: {
        CHECK(ui.captured());
        // A query change, source replacement and release share one batch.
        auto search=std::ranges::find(view.rows,"search",&RowSnapshot::key);
        CHECK(search!=view.rows.end() && ui.focus(search->id));
        CHECK(ui.editText({EditKind::SelectAll}) && ui.editText({EditKind::Insert,"其他"}));
        scene.setItems("catalog",catalog(300));
        finger(SDL_EVENT_FINGER_UP,test.origin);
        break;
    }
    case 27:
        CHECK(!ui.captured() && value("instances.NoSelection") && scene.page()=="Library");
        CHECK(value("instances.First")==0 && rect("instances/305").h>0);
        if (!test.reflow) return true;
        finger(SDL_EVENT_FINGER_DOWN,rect("instances/305"));
        break;
    case 28:
        CHECK(ui.captured());
        // Keep the same key visible so that only the resize cancels the tap.
        resizeWindow(1337,543);
        break;
    case 29:
        CHECK(view.width==1337 && view.height==543 && scene.layout()=="Compact");
        CHECK(!ui.captured());
        probeTab();
        finger(SDL_EVENT_FINGER_UP,rect("instances/305"));
        window(SDL_EVENT_WINDOW_EXPOSED);
        break;
    case 30:
        checkTab();
        CHECK(scene.page()=="Library" && value("instances.NoSelection"));
        startDrag("instances/305");
        break;
    case 31:
        CHECK(value("instances.First")==1);
        window(SDL_EVENT_WINDOW_FOCUS_LOST);
        finishDrag();
        break;
    case 32:
        CHECK(value("instances.First")==1 && !ui.captured());
        CHECK(std::ranges::none_of(view.rows,&RowSnapshot::focused));
        finger(SDL_EVENT_FINGER_DOWN,rect("instances/305"));
        break;
    case 33:
        CHECK(ui.captured());
        window(SDL_EVENT_WINDOW_FOCUS_LOST);
        finger(SDL_EVENT_FINGER_UP,rect("instances/305"));
        break;
    case 34:
        CHECK(!ui.captured() && value("instances.NoSelection") && scene.page()=="Library");
        finger(SDL_EVENT_FINGER_DOWN,rect("instances/305"));
        finger(SDL_EVENT_FINGER_UP,rect("instances/305"));
        break;
    case 35:
        CHECK(scene.page()=="Home" && value("instances.Key")==305);
        resizeWindow(420,810);
        break;
    case 36:
        CHECK(scene.layout()=="Phone" && value("instances.Key")==305 && !ui.captured());
        CHECK(scene.page()=="Home" && rect("playLocal").w>0 && scene.notifications().size()==1);
        scene.notify("第二条");
        scene.notify("第三条");
        break;
    case 37: {
        // The launch toast may have timed out on a slow compositor. Both
        // taps hit the same published notification in either case.
        test.toast=value("inbox.Current");
        CHECK(test.toast==1 || test.toast==2);
        auto close=rect("dismissNotice");
        for (int i=0;i<2;++i) {
            finger(SDL_EVENT_FINGER_DOWN,close);
            finger(SDL_EVENT_FINGER_UP,close);
        }
        break;
    }
    case 38:
        CHECK(value("inbox.Current")==test.toast+1 && scene.notifications().size()==3);
        CHECK(!ui.captured() && rect("dismissNotice").w>0);
        return true;
    }
    return false;
}
}
int main(int argc,char** argv) try {
    CHECK((argc==3 || (argc==4 && std::string_view(argv[3])=="--reflow")) && detail::mobileMode());
    std::ifstream file(argv[1],std::ios::binary);
    CHECK(file);
    std::string code{std::istreambuf_iterator<char>(file),{}};
    fast::Scene scene(code);
    Probe test{scene,argc==4};
    scene.column().record(true);
    scene.setItems("catalog",catalog(0));
    scene.navigate("Library");
    fast::Options options;
    options.font=argv[2];
    options.reducedMotion=true;
    fast::runProbed(scene,850,570,options,probe,&test);
    CHECK(test.step==(test.reflow ? 38 : 27));
    fast::Scene replay(code);
    replay.column().replay(scene.graph().stopRecording());
    CHECK(replay.notifications()==scene.notifications() && replay.page()==scene.page());
    for (auto key : {"instances.Key","instances.First","inbox.Current"})
        CHECK(replay.graph().read(replay.state(key))==scene.graph().read(scene.state(key)));
    CHECK(fast::svg(replay.sample(test.sampleTime,true))==fast::svg(scene.sample(test.sampleTime,true)));
    std::cout<<"Mobile input and replay passed\n";
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
