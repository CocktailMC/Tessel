#include <tessel/fast.hpp>
int main() {
    tessel::fast::Scene scene(R"(view App(240,80) {
        source data;
        notifications inbox(2,0);
        int openedFlag=0;
        string caption="Ready";
        Button test=new(0,0,240,80){Text=caption, Hover=Lift(120), Visible=data.Unbound};
        ListView list=new(0,0,120,80){Items=data, Visible=data.Count != 0};
        Text empty=new(0,0,120,80){Text="Empty",Visible=data.Ready && data.Count == 0};
        Button open=new(120,0,120,80){Text="Open", RequiresSelection=list};
        event Submit;
        wire test.Click => Submit;
        wire open.Click => openedFlag.Set(1);
        wire open.Click => inbox.Post("Opened " + list.Selected);
        wire list.Key => openedFlag.Reset;
    })");
    auto& g=scene.graph();
    auto& view=scene.column();
    auto count=g.counter("calls");
    auto opened=g.fold<std::int64_t>("opened",std::int64_t{-1},[](auto,auto key){return key;});
    g.wire(scene.selectionClick("open"),opened.in);
    g.wire(scene.event("Submit"),count.inc);
    g.set(scene.text("caption"),std::string("Save"));
    view.update(240,80);
    if (!view.invoke("test")) return 1;
    view.update(240,80);
    if (g.read(count.value)!=1 || tessel::fast::svg(scene.sample(0,true)).find("Save")==std::string::npos) return 2;
    scene.setItems("data",tessel::ListModel({{7,"Example"}}));
    view.update(240,80);
    if (!view.invoke("list/7")) return 3;
    view.update(240,80);
    if (!view.invoke("open")) return 4;
    view.update(240,80);
    if (g.read(opened.value)!=7 || g.read(scene.state("list.Key"))!=7 || g.read(scene.items("data")).size()!=1) return 5;
    if (!g.read(scene.state("openedFlag"))) return 6;
    scene.setItems("data",{});
    view.update(240,80);
    auto history=scene.notifications();
    if (history.size()!=1 || history.front().text!="Opened Example") return 7;
    if (tessel::fast::svg(scene.sample(0,true)).find("Empty")==std::string::npos) return 8;
    if (scene.nextFrameDelay()!=-1) return 9;
    return g.read(scene.state("openedFlag"))!=0;
}
