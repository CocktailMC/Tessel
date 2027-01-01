#include <tessel/flow.hpp>
#include <iostream>

using namespace tessel::flow;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while(false)

template<class From,class To>
concept Connectable=requires(Graph& g,From src,To dst) { g.wire(src,dst); };
static_assert(Connectable<ctg_text_value_out,ctg_text_value_in>);
static_assert(Connectable<ctg_text_event_out,ctg_text_event_in>);
static_assert(!Connectable<ctg_text_value_out,ctg_text_event_in>);
static_assert(!Connectable<ctg_text_event_out,ctg_text_value_in>);
static_assert(!Connectable<ctg_text_event_out,ctg_event_in>);
static_assert(!Connectable<ctg_text_value_out,ctg_value_in>);
static_assert(!Connectable<ctg_text_value_in,ctg_text_value_out>);

namespace {
void pendingView() {
    Graph g;
    auto value=g.source("source",1);
    g.wire(value,g.number("label","Count"));
    CHECK(g.needsUpdate() && !g.state().pending);
    g.update(320,160);
    CHECK(!g.needsUpdate());
    g.set(value,2);
    g.tick(); // Graph-only hosts may commit before the next paint.
    CHECK(!g.state().pending && g.needsUpdate());
    g.update(320,160);
    CHECK(!g.needsUpdate() && g.svg().find(">2</text>")!=std::string::npos);
}

struct Form {
    Graph g;
    ctg_text_field_ports a=g.textField("first","输入","初");
    ctg_text_field_ports b=g.textField("second","输入");
    ctg_text_length_ports length=g.textLength("length");
    ctg_last_text_ports last=g.lastText("last");
    ctg_count_text_ports count=g.countText("count");
    ctg_counter_ports sent=g.counter("sent");
    Form() {
        g.wire(a.value,length.in);
        g.wire(a.inserted,last.in,Policy::Deferred);
        g.wire(a.inserted,count.in,Policy::Immediate);
        g.wire(a.submit,sent.inc);
    }
    void draw() { g.update(300,240); }
};

void segmentSelection() {
    Graph g;
    auto field=g.textField("q","搜索");
    g.record(true);
    g.update(320,140);
    g.route(CTG_TAB);
    CHECK(g.editText(Edit::Insert,"文档/a🍵.md"));
    CHECK(g.editText(Edit::SegmentLeft) && g.editText(Edit::SegmentLeft));
    CHECK(g.editText(Edit::SegmentRight,{},-1,0,true));
    CHECK(g.editText(Edit::Insert,"报告"));
    g.update(320,140);
    CHECK(g.read(field.value)=="文档/报告.md");
    auto tape=g.stop();
    CHECK(tape.find("\ntext 8 5 0 1 0:\n")!=tape.npos);
    Graph copy;
    auto other=copy.textField("q","搜索");
    copy.replay(tape);
    CHECK(copy.read(other.value)==g.read(field.value) && copy.inspect(true)==g.inspect(true));
}

void test() {
    Form f;
    auto& g=f.g;
    g.record(true);
    f.draw();
    CHECK(!g.editText(Edit::Insert,"ignored"));
    g.route(CTG_TAB);
    f.draw();
    CHECK(!g.needsUpdate());
    CHECK(g.editText(Edit::Compose,"lan",0,3));
    CHECK(g.needsUpdate() && !g.state().pending);
    f.draw();
    CHECK(g.read(f.a.value)=="初" && g.svg().find("初lan")!=std::string::npos);
    CHECK(!g.editText(Edit::Backspace));
    g.pushFocus(f.b.scope);
    CHECK(g.editText(Edit::Insert,"另一个"));
    f.draw();
    CHECK(g.read(f.b.value)=="另一个" && g.read(f.count.value)==0);
    g.popFocus();
    f.draw();
    CHECK(g.svg().find("lan")==std::string::npos);
    CHECK(g.editText(Edit::SelectAll));
    CHECK(g.editText(Edit::Insert,std::string("蓝🍵")));
    g.route(CTG_ENTER);
    CHECK(g.read(f.a.value)=="初");
    f.draw();
    auto committed=g.read(f.a.value);
    CHECK(g.read(f.length.out)==2 && g.read(f.count.value)==1 && g.read(f.sent.value)==1);
    CHECK(g.read(f.last.value).empty() && g.needsUpdate());
    f.draw();
    CHECK(g.read(f.last.value)=="蓝🍵" && !g.needsUpdate());
    CHECK(g.editText(Edit::Undo));
    f.draw();
    CHECK(g.read(f.a.value)=="初" && g.read(f.length.out)==1);
    CHECK(g.editText(Edit::Redo));
    f.draw();
    CHECK(g.read(f.a.value)==committed && g.read(f.count.value)==1 && !g.needsUpdate());
    auto tape=g.stop();
    CHECK(committed=="蓝🍵");
    Form copy;
    auto bad=tape;
    auto pos=bad.find("3:lan");
    CHECK(pos!=std::string::npos);
    bad[pos+2]='\0';
    try { copy.g.replay(bad); throw std::runtime_error("malformed preedit accepted"); }
    catch (const Error& e) { CHECK(e.status==CTG_INVALID); }
    CHECK(copy.g.state().frame==0);
    copy.g.replay(tape);
    CHECK(copy.g.read(copy.a.value)==committed && copy.g.read(copy.b.value)=="另一个");
    CHECK(copy.g.svg()==g.svg() && copy.g.inspect(true)==g.inspect(true));
}
}

int main() try {
    pendingView();
    segmentSelection();
    test();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
