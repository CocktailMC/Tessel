#include <tessel/column.hpp>
#include <iostream>

using namespace tessel;
using enum InputKind;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error("failed: " #expr); } while(false)

struct Fixture {
    Graph g;
    Counter a = g.counter("a"), b = g.counter("b");
    ValueOut<float> height = g.source("height",40.f);
    Column ui{g,{10,5}};
    Fixture() {
        auto value = ui.number("number","Total",{30,16});
        auto one = ui.button("one","Add",{40,16});
        auto two = ui.button("two","Second",{40,16});
        ui.bindHeight("one",height);
        g.wire(one.activate,a.inc);
        g.wire(two.activate,b.inc);
        g.wire(a.value,value.value);
        ui.update(200,160);
    }
};
void pointer() {
    Fixture f;
    auto& ui = f.ui;
    auto before = ui.snapshot();
    CHECK(before.rows[0].name == "Total" && before.rows[0].text == "0");
    CHECK(before.rows[1].bounds.y == 45 && before.rows[2].bounds.y == 90);
    ui.route({Down,10,45}); // transparent rounded corner
    CHECK(!ui.captured());
    ui.route({Down,50,60});
    ui.route({Leave});
    CHECK(ui.captured());
    auto held = ui.update(200,160);
    CHECK(held.rows[1].pressed && held.rows[1].focused && !held.rows[1].hovered);
    ui.route({Up,50,100}); // release over another button
    CHECK(!ui.captured());
    ui.route({Down,50,60});
    ui.route({Blur});
    ui.route({Up,50,60});
    CHECK(!ui.update(200,160).rows[1].focused);
    CHECK(f.g.read(f.a.value) == 0 && f.g.read(f.b.value) == 0);
    for (int i=0;i<2;++i) {
        ui.route({Down,60,60});
        ui.route({Move,500,100});
        ui.route({Up,60,60});
    }
    CHECK(f.g.read(f.a.value) == 0);
    auto after = ui.update(200,160);
    CHECK(after.rows[0].text == "2" && before.rows[0].text == "0");
    CHECK(f.g.trace().front().policy == Policy::Immediate);
    CHECK(f.g.trace().back().to == "number.in");
    CHECK(ui.update(200,160).frame == after.frame);
    CHECK(f.g.read(f.a.value) == 2);
}
void keys() {
    Fixture f;
    auto& ui = f.ui;
    ui.route({Enter}); // no initial target
    ui.route({Tab});
    ui.route({Space});
    ui.route({Space,0,0,false,true});
    ui.route({Tab});
    ui.route({Enter});
    ui.route({Tab});
    ui.route({Tab,0,0,true});
    CHECK(ui.update(200,160).rows[2].focused);
    CHECK(f.g.read(f.a.value) == 1 && f.g.read(f.b.value) == 1);
    ui.route({Blur});
    ui.route({Tab,0,0,true});
    ui.route({Enter});
    CHECK(!ui.invoke("number") && !ui.invoke("missing") && ui.invoke("one"));
    ui.update(200,160);
    CHECK(f.g.read(f.a.value) == 2 && f.g.read(f.b.value) == 2);
}
void resize() {
    Fixture f;
    auto& ui = f.ui;
    ui.route({Down,250,60});
    CHECK(!ui.captured());
    f.g.set(f.height,60.f);
    auto large = ui.update(300,160);
    CHECK(large.rows[1].bounds.w == 280 && large.rows[2].bounds.y == 110);
    ui.route({Down,250,95});
    CHECK(ui.captured());
    auto small = ui.update(15,30);
    CHECK(!ui.captured() && !small.rows[1].canInvoke() && !small.rows[1].focused);
    CHECK(!ui.invoke("one"));
    ui.route({Tab});
    ui.route({Up,250,95});
    ui.update(300,160);
    CHECK(f.g.read(f.a.value) == 0);
    ui.route({Down,250,95});
    ui.route({Up,250,95});
    ui.update(300,160);
    CHECK(f.g.read(f.a.value) == 1);
    f.g.set(f.height,-1.f);
    try { ui.update(300,160); throw std::runtime_error("accepted invalid constraint"); }
    catch (const std::invalid_argument&) {}
    CHECK(ui.snapshot().rows[1].bounds.h == 60 && f.g.read(f.height) == 60);
}
int main() try {
    pointer();
    keys();
    resize();
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
