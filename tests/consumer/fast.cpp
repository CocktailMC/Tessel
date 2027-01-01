#include <tessel/fast.hpp>
int main() {
    tessel::fast::Scene scene(R"(view App(240,80) {
        string caption="Ready";
        Button test=new(0,0,240,80){Text=caption, Hover=Lift(120)};
        event Submit;
        wire test.Click => Submit;
    })");
    auto& g=scene.graph();
    auto& view=scene.column();
    auto count=g.counter("calls");
    g.wire(scene.event("Submit"),count.inc);
    g.set(scene.text("caption"),std::string("Save"));
    view.update(240,80);
    if (!view.invoke("test")) return 1;
    view.update(240,80);
    return g.read(count.value)!=1 || tessel::fast::svg(scene.sample(0,true)).find("Save")==std::string::npos;
}
