#include <tessel/flow.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <type_traits>

using namespace tessel::flow;
#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(#__VA_ARGS__); } while(false)
template<class A,class B>
concept Connects=requires(Graph& g,A a,B b) { g.wire(a,b); };
static_assert(Connects<ctg_model_out,ctg_model_in>);
static_assert(!Connects<ctg_model_in,ctg_model_out>);
static_assert(!Connects<ctg_text_value_out,ctg_model_in>);
static_assert(!Connects<ctg_model_out,ctg_value_in>);

template<class F>
void rejects(int status,F f) {
    try { f(); }
    catch (const Error& e) { CHECK(e.status==status); return; }
    throw std::runtime_error("unexpected success");
}

namespace {
const ListItem rows[]={{8,"蓝色"},{9,"红"},{2,"蓝色"},{UINT32_MAX,"深蓝"}};

struct Scene {
    Graph g;
    ctg_model_out data=g.modelSource("data",rows);
    ctg_model_out backup=g.modelSource("backup",std::span(rows).first(2));
    ctg_text_field_ports query=g.textField("query","搜索");
    ctg_keyed_list_ports list=g.keyedList("list",32,2);
    ctg_model_filter_ports hits=g.modelFilter("hits");
    ctg_model_position_ports pos=g.modelPosition("pos");
    ctg_index_ports selected=g.lastIndex("selected");
    uint64_t input;
    explicit Scene(Policy policy=Policy::Batched) {
        input=g.wire(data,hits.items,policy);
        g.wire(query.value,hits.query);
        g.wire(hits.out,list.items);
        g.wire(hits.out,pos.items);
        g.wire(list.scroll,pos.scroll);
        g.wire(pos.first,list.first);
        g.wire(list.activate,selected.in);
    }
    void draw() {
        g.update(320,200);
        CHECK(g.read(pos.count)==int64_t(g.modelSize(hits.out)));
    }
};

void searchShortcut() {
    Scene s,other;
    auto& g=s.g;
    rejects(CTG_HANDLE,[&]{g.bindSearch(other.query.value,s.list.activate);});
    rejects(CTG_HANDLE,[&]{g.bindSearch(s.query.value,other.list.activate);});
    g.bindSearch(s.query.value,s.list.activate);
    g.record(true);
    s.draw();
    CHECK(g.focusSearch() && g.editText(Edit::Insert,"蓝"));
    s.draw();
    g.route(CTG_ARROW_DOWN);
    g.route(CTG_LIST_END);
    s.draw();
    g.route(CTG_ENTER);
    s.draw();
    CHECK(g.read(s.selected.value)==UINT32_MAX);
    CHECK(g.focusSearch() && g.editText(Edit::Insert,"红"));
    s.draw();
    CHECK(g.modelSize(s.hits.out)==1 && g.modelItem(s.hits.out,0)==rows[1]);
    CHECK(g.read(s.selected.value)==UINT32_MAX);
    other.g.replay(g.stop());
    CHECK(other.g.inspect(true)==g.inspect(true) && !other.g.focusSearch());
}

void changes() {
    Scene s;
    auto& g=s.g;
    s.draw();
    auto saved=g.modelItem(s.data,3);
    CHECK(saved==rows[3]);
    g.scroll(40,90,INT32_MAX);
    s.draw();
    CHECK(g.read(s.pos.first)==3);
    g.set(s.data,rows);
    s.draw();
    CHECK(g.read(s.pos.first)==3);
    g.route(CTG_TAB);
    CHECK(g.editText(Edit::Insert,"蓝"));
    s.draw();
    CHECK(g.read(s.pos.first)==0 && g.modelSize(s.hits.out)==3);
    CHECK(g.modelItem(s.hits.out,1)==rows[2]);
    g.scroll(40,90,1);
    s.draw();
    CHECK(g.read(s.pos.first)==1);
    // A changed non-match leaves the filtered model and its offset intact.
    ListItem next[]={rows[0],{9,"绿"},rows[2],rows[3]};
    g.set(s.data,next);
    s.draw();
    CHECK(g.read(s.pos.first)==1);
    std::swap(next[0],next[2]);
    g.set(s.data,next);
    g.scroll(40,90,1); // The old viewport's wheel action cannot scroll new results.
    s.draw();
    CHECK(g.read(s.pos.first)==0 && !g.needsUpdate());
    CHECK(g.modelSize(s.hits.out)==3 && g.modelItem(s.hits.out,0)==rows[2]);
    g.invoke("list/rows/2");
    s.draw();
    CHECK(g.read(s.selected.value)==2);
    g.set(s.data,{});
    s.draw();
    CHECK(g.modelSize(s.hits.out)==0 && g.read(s.selected.value)==2 && saved==rows[3]);
    rejects(CTG_ARGUMENT,[&]{(void)g.modelItem(s.hits.out,0);});
}

void transaction() {
    Scene s;
    auto& g=s.g;
    s.draw();
    g.scroll(40,90,2);
    s.draw();
    rejects(CTG_INVALID,[&]{g.rewire(0,s.input,"hits.out",Policy::Deferred);});
    rejects(CTG_INVALID,[&]{g.rewire(0,s.input,"query/field/value.out",Policy::Batched);});
    g.rewire(0,s.input,"backup.out",Policy::Batched,true);
    CHECK(g.state().revision==0 && g.read(s.pos.first)==2 && g.read(s.pos.count)==4);
    g.rewire(0,s.input,"backup.out",Policy::Batched);
    CHECK(g.read(s.pos.first)==0 && g.read(s.pos.count)==2 && g.needsUpdate());
    s.draw();
    CHECK(g.modelSize(s.hits.out)==2 && !g.needsUpdate());
    rejects(CTG_INVALID,[&]{g.unmount(s.list.scope);});
    CHECK(g.state().revision==1 && g.modelItem(s.hits.out,0)==rows[0]);
}

void extendQuery() {
    Scene s;
    auto& g=s.g;
    s.draw();
    g.route(CTG_TAB);
    CHECK(g.editText(Edit::Insert,"蓝"));
    s.draw();
    CHECK(g.read(s.pos.count)==3);
    CHECK(g.editText(Edit::Insert,"色"));
    s.draw();
    CHECK(g.read(s.pos.count)==2 && g.modelItem(s.hits.out,1).key==2);
    CHECK(g.editText(Edit::Insert,"笔"));
    s.draw();
    CHECK(g.read(s.pos.count)==0);
    // An extended miss cannot be reused when the source changes in the same tick.
    ListItem replacement[]={{2,"绿"},{9,"蓝色笔记"},{8,"蓝色笔"},{7,"蓝色笔记"}};
    g.set(s.data,replacement);
    CHECK(g.editText(Edit::Insert,"记"));
    s.draw();
    CHECK(g.read(s.pos.count)==2 && g.modelItem(s.hits.out,1).key==7);
    CHECK(g.editText(Edit::Backspace));
    s.draw();
    CHECK(g.read(s.pos.count)==3 && g.modelItem(s.hits.out,1).key==8);
}

void replay() {
    Scene s(Policy::Deferred);
    auto& g=s.g;
    g.record(true);
    s.draw();
    ListItem replacement[]={{42,"新:🍵"},{7,"后一项"}};
    g.set(s.data,replacement);
    replacement[0].label.clear();
    s.draw();
    CHECK(g.modelSize(s.data)==2 && g.modelSize(s.hits.out)==4 && g.needsUpdate());
    s.draw();
    CHECK(g.modelItem(s.hits.out,0)==ListItem{42,"新:🍵"});
    CHECK(g.modelSize(s.hits.out)==2 && !g.needsUpdate());
    auto tape=g.stop(), bad=tape;
    auto at=bad.find("42 8:新:🍵");
    CHECK(at!=std::string::npos);
    bad.replace(at,2,"7");
    Scene copy(Policy::Deferred);
    rejects(CTG_INVALID,[&]{copy.g.replay(bad);});
    CHECK(copy.g.state().frame==0 && copy.g.modelSize(copy.data)==4);
    copy.g.replay(tape);
    CHECK(copy.g.inspect(true)==g.inspect(true) && copy.g.svg()==g.svg());
    CHECK(copy.g.modelItem(copy.data,1)==replacement[1]);
}

void lineSource() {
    Graph g;
    rejects(CTG_INVALID,[&]{g.modelLines("data","ok\n\xff");});
    auto data=g.modelLines("data",std::string("\xef\xbb\xbf🍵\r\n\n🍵\n"));
    g.record(true);
    g.tick();
    CHECK(g.modelSize(data)==3 && g.modelItem(data,0)==ListItem{1,"🍵"});
    CHECK(g.modelItem(data,1)==ListItem{2,""});
    CHECK(g.modelItem(data,2)==ListItem{3,"🍵"});
    g.set(data,rows);
    g.tick();
    auto tape=g.stop();
    Graph changed;
    auto other=changed.modelLines("data","🍵\n\n茶");
    rejects(CTG_INVALID,[&]{changed.replay(tape);});
    CHECK(changed.state().frame==0 && changed.modelItem(other,2)==ListItem{3,"茶"});
    Graph copy;
    auto source=copy.modelLines("data","🍵\n\n🍵");
    copy.replay(tape);
    CHECK(copy.modelSize(source)==4 && copy.modelItem(source,0)==rows[0]);

    // File errors must leave the graph and key free for a retry. Once loaded,
    // the same recording works without access to the original path.
    namespace fs=std::filesystem;
    auto dir=fs::temp_directory_path()/("tessel-lines-"+std::to_string(std::random_device{}()));
    CHECK(fs::create_directory(dir));
    auto path=dir/u8"中文 list.txt";
    auto utf8=path.u8string();
    std::string name(utf8.begin(),utf8.end());
    Graph file;
    rejects(CTG_RUNTIME,[&]{file.modelFile("data",name.c_str());});
    CHECK(std::ofstream(path,std::ios::binary)<<"🍵\n\n\xff");
    rejects(CTG_INVALID,[&]{file.modelFile("data",name.c_str());});
    CHECK(std::ofstream(path,std::ios::binary)<<"\xef\xbb\xbf🍵\r\n\r\n🍵");
    auto loaded=file.modelFile("data",name.c_str());
    rejects(CTG_RUNTIME,[&]{Graph::saveNewRecording(name.c_str(),tape);});
    file.record(true);
    rejects(CTG_RUNTIME,[&]{file.stopToNewFile(name.c_str());});
    rejects(CTG_STATE,[&]{(void)file.stop();});
    CHECK(file.loadRecording(name.c_str())=="\xef\xbb\xbf🍵\r\n\r\n🍵");
    CHECK(fs::remove(path));
    file.record(true);
    auto expected=file.stop();
    file.record(true);
    file.stopToNewFile(name.c_str());
    CHECK(file.loadRecording(name.c_str())==expected && fs::remove(path));
    Graph::saveNewRecording(name.c_str(),tape);
    auto saved=file.loadRecording(name.c_str());
    static_assert(!std::is_copy_constructible_v<Recording>);
    Recording opened(name.c_str());
    auto view=opened.bytes();
    Recording moved(std::move(opened));
    CHECK(opened.bytes().empty() && moved.bytes().data()==view.data());
    CHECK(saved==tape && fs::remove(path) && fs::remove(dir));
    file.validate();
    // Graph scratch storage can change without invalidating an open file.
    CHECK(!file.inspect().empty() && view==saved);
    rejects(CTG_RUNTIME,[&]{file.replayFile(name.c_str());});
    CHECK(file.modelItem(loaded,2)==ListItem{3,"🍵"});
    file.replayBytes(view);
    CHECK(file.modelSize(loaded)==4 && file.modelItem(loaded,0)==rows[0]);
    Graph another;
    auto again=another.modelLines("data","🍵\n\n🍵");
    another.replayBytes(moved.bytes());
    CHECK(another.modelItem(again,0)==rows[0]);
}

void oversizedView() {
    Scene s;
    auto& g=s.g;
    // The model fits in a field. Its visible '&' characters expand sixfold
    // in the JSON snapshot, crossing the limit on the first update.
    ListItem input[]={{42,std::string(3*1024*1024,'&')},{7,"茶"}};
    g.record(true);
    g.set(s.data,input);
    s.draw();
    CHECK(g.modelSize(s.hits.out)==2);
    g.route(CTG_TAB);
    CHECK(g.editText(Edit::Insert,"茶"));
    s.draw();
    CHECK(g.modelSize(s.hits.out)==1);
    g.route(CTG_ARROW_DOWN);
    g.route(CTG_ENTER);
    s.draw();
    CHECK(g.read(s.selected.value)==7);
    rejects(CTG_INVALID,[&]{g.stopToNewFile(".");});
    rejects(CTG_STATE,[&]{(void)g.stop();});
    g.set(s.data,rows);
    s.draw();
    CHECK(g.modelSize(s.hits.out)==0 && g.read(s.selected.value)==7);
}
}

int main() try {
    searchShortcut();
    lineSource();
    changes();
    extendQuery();
    transaction();
    replay();
    oversizedView();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
