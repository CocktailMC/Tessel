#include <tessel/flow.hpp>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <iomanip>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#endif

using namespace tessel::flow;

static void debug(Graph& g) {
    g.update(420,580);
    std::cout<<g.inspect(true)<<std::endl;
    std::string line;
    while (std::getline(std::cin,line)) try {
        std::istringstream in(line);
        std::string cmd,path;
        in>>cmd;
        bool preview=cmd=="preview";
        if (cmd=="invoke" && in>>std::quoted(path)) g.invoke(path.c_str());
        else if (preview || cmd=="apply") {
            uint64_t revision,wire;
            unsigned policy;
            if (!(in>>revision>>wire>>policy>>std::quoted(path))) throw std::runtime_error("invalid edit");
            g.rewire(revision,wire,path.c_str(),Policy(policy),preview);
        } else if (cmd!="step") throw std::runtime_error("invalid operation");
        if (!preview) g.update(420,580);
        std::cout<<g.inspect(true)<<std::endl;
    } catch (const std::exception& e) { std::cout<<"! "<<e.what()<<std::endl; }
}

static void textDemo(Graph& g,const std::string& action,const char* path) {
    auto field=g.textField("query","输入文字，按回车提交");
    auto length=g.textLength("length");
    auto inserts=g.countText("inserts");
    auto last=g.lastText("last");
    auto submits=g.counter("submits");
    g.wire(field.value,length.in);
    g.wire(field.inserted,inserts.in);
    g.wire(field.inserted,last.in);
    g.wire(field.submit,submits.inc);
    auto metric=[&](const char* key,const char* title,ctg_value_out value) {
        g.label((std::string(key)+"Title").c_str(),title);
        g.wire(value,g.number(key,title));
    };
    metric("size","字符数",length.out);
    metric("fragments","插入次数",inserts.value);
    metric("sent","提交次数",submits.value);
    if (action=="--text") {
        g.update(420,460);
        g.route(CTG_TAB);
        g.run("Tessel Text",420,460,path);
    } else if (action=="--text-record") {
        g.record(true);
        auto frame=[&]{g.update(420,460); std::cout<<g.inspect(true)<<'\n';};
        auto edit=[&](Edit kind,std::string_view text={},int start=-1,int length=0,bool extend=false) {
            if (!g.editText(kind,text,start,length,extend)) throw std::runtime_error("unhandled text edit");
        };
        frame();
        g.route(CTG_TAB);
        edit(Edit::Compose,"lan",1,2);
        g.route(CTG_ENTER);
        if (!g.needsUpdate() || g.state().pending) throw std::runtime_error("unexpected preedit state");
        frame();
        edit(Edit::Insert,"蓝");
        edit(Edit::Insert,"蓝");
        frame();
        edit(Edit::Insert,"🍵A");
        frame();
        edit(Edit::Place,{},1);
        edit(Edit::Place,{},3,0,true);
        frame();
        edit(Edit::Compose,"lv",2);
        frame();
        g.route(CTG_CANCEL);
        edit(Edit::Insert,"绿");
        g.route(CTG_ENTER);
        g.route(CTG_ENTER,0,0,CTG_REPEAT);
        frame();
        edit(Edit::Home);
        edit(Edit::DeleteForward);
        edit(Edit::End);
        edit(Edit::Backspace);
        frame();
        edit(Edit::SelectAll);
        edit(Edit::Insert,"<&");
        frame();
        edit(Edit::Left,{},-1,0,true);
        frame();
        edit(Edit::Right);
        g.route(CTG_BLUR);
        if (g.editText(Edit::Insert,"ignored")) throw std::runtime_error("unfocused edit");
        frame();
        std::ofstream file(path,std::ios::binary);
        file.exceptions(std::ios::badbit|std::ios::failbit);
        file<<g.stop();
    } else {
        std::ifstream file(path,std::ios::binary);
        g.replay(std::string(std::istreambuf_iterator<char>(file),{}));
        std::cout<<g.read(field.value)<<'\n'<<g.read(last.value)<<'\n'
                 <<g.read(length.out)<<' '<<g.read(inserts.value)<<' '<<g.read(submits.value)<<'\n'
                 <<g.inspect(true)<<'\n'<<g.svg();
    }
}

static int32_t resultRank(std::string_view text) {
    int32_t rank;
    auto end=text.data()+text.size();
    auto [p,error]=std::from_chars(text.data(),end,rank);
    if (error!=std::errc{} || p!=end || rank<1) throw std::runtime_error("invalid result rank");
    return rank;
}

static std::string readFile(const char* path,std::streamoff limit) {
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    std::streamoff size=file.tellg();
    if (size<0 || size>limit) throw std::runtime_error("cannot read file or file too large");
    std::string bytes(size_t(size),'\0');
    if (!file.seekg(0).read(bytes.data(),size) || file.peek()!=EOF || file.bad())
        throw std::runtime_error("cannot read file");
    return bytes;
}

static void saveNewRecording(const char* path,const std::string& tape) {
    // Exclusive creation also protects aliases and hard links to the source.
#ifdef _WIN32
    int fd=_open(path,_O_WRONLY|_O_CREAT|_O_EXCL|_O_BINARY,_S_IREAD|_S_IWRITE);
    if (fd<0) throw std::runtime_error("cannot create recording, use a new path");
    auto n=_write(fd,tape.data(),unsigned(tape.size()));
    if (_close(fd) || n<0 || size_t(n)!=tape.size()) throw std::runtime_error("cannot write recording");
#else
    auto file=std::fopen(path,"wbx");
    if (!file) throw std::runtime_error("cannot create recording, use a new path");
    auto written=std::fwrite(tape.data(),1,tape.size(),file);
    if (std::fclose(file) || written!=tape.size()) throw std::runtime_error("cannot write recording");
#endif
}

static void searchDemo(Graph& g,const std::string& action,const char* argument,
                       const char* source,const char* recording,int32_t rank=1) {
    auto data=[&] {
        if (source) return g.modelLines("file",readFile(source,INT32_MAX));
        std::vector<ListItem> rows;
        rows.reserve(100000);
        for (uint32_t key=1;key<=100000;++key)
            rows.push_back({key,(key%2 ? "蓝色 #" : "绿色 #")+std::to_string(key)});
        return g.modelSource("data",rows);
    }();
    auto tape=action=="--search-replay" ? readFile(argument,64*1024*1024) : std::string{};
    // Recognize the previous example's numeric rows in the initial graph.
    // replay() still verifies the entire graph, model and every view.
    auto header=std::string_view(tape).substr(0,tape.find('\n'));
    bool legacy=header.find(R"({"key":"matches","op":"map")")!=header.npos;
    auto query=g.textField("query","输入关键词筛选");
    ctg_value_in matches{},chosen{};
    ctg_keyed_list_ports items;
    if (legacy) {
        g.label("matchesTitle","匹配行数");
        matches=g.number("matches","匹配行数");
        g.label("chosenTitle","已选键");
        chosen=g.number("chosen","已选键");
        items=g.keyedList("items");
    } else {
        auto panel=g.searchPanel("items");
        g.wire(data,panel.source);
        items=panel.list;
        chosen=panel.selected;
    }
    auto filter=g.modelFilter("filter");
    auto position=g.modelPosition("offset");
    auto selected=g.lastIndex("selection");
    g.wire(data,filter.items);
    g.wire(query.value,filter.query);
    g.wire(filter.out,items.items);
    g.wire(filter.out,position.items);
    g.wire(items.scroll,position.scroll);
    g.wire(position.first,items.first);
    if (legacy) g.wire(position.count,matches);
    g.wire(items.activate,selected.in);
    g.wire(selected.value,chosen);
    if (action=="--search" || action=="--search-pick") {
        if (recording) g.record(true);
        g.update(480,640);
        g.route(CTG_TAB);
        if (action=="--search-pick") {
            std::string_view queryText=argument;
            if (!queryText.empty() && !g.editText(Edit::Insert,queryText))
                throw std::runtime_error("query was not accepted");
            g.update(480,640);
            if (size_t(rank)<=g.modelSize(filter.out)) {
                if (rank>1) {
                    g.scroll(60,176,rank-1);
                    g.update(480,640);
                }
                g.route(CTG_ARROW_DOWN);
                g.route(CTG_ENTER);
                g.update(480,640);
                if (g.read(selected.value)!=g.modelItem(filter.out,size_t(rank-1)).key)
                    throw std::runtime_error("could not select requested result");
            }
        } else g.run("Tessel Flow Search",480,640,argument);
        if (recording) saveNewRecording(recording,g.stop());
    } else if (action=="--search-record") {
        g.record(true);
        auto frame=[&]{g.update(480,282); std::cout<<g.inspect(true)<<'\n';};
        frame();
        g.scroll(60,176,74100);
        frame();
        g.route(CTG_TAB);
        g.editText(Edit::Compose,"lan",1,2);
        frame();
        g.editText(Edit::Insert,"蓝");
        g.route(CTG_ARROW_DOWN);
        g.route(CTG_ENTER);
        frame();
        frame();
        g.route(CTG_LIST_END);
        g.route(CTG_ENTER);
        frame();
        frame();
        ListItem changed[]={{7,"蓝色同名"},{99999,"蓝色同名"},{42,"绿色"},{UINT32_MAX,"蓝色终点"}};
        g.set(data,changed);
        frame();
        g.route(CTG_DOWN,60,220);
        std::swap(changed[0],changed[1]);
        changed[0].label="蓝色改名";
        g.set(data,changed);
        frame();
        g.route(CTG_UP,60,220); // The row under the pointer now has a different key.
        frame();
        g.route(CTG_ARROW_DOWN);
        g.route(CTG_ENTER);
        frame();
        g.route(CTG_DOWN,60,40);
        g.route(CTG_UP,60,40);
        g.editText(Edit::SelectAll);
        g.editText(Edit::Insert,"空");
        frame();
        g.editText(Edit::SelectAll);
        g.editText(Edit::Backspace);
        frame();
        g.route(CTG_ARROW_DOWN);
        g.route(CTG_LIST_END);
        g.route(CTG_ENTER);
        frame();
        frame();
        g.set(data,{});
        frame();
        std::ofstream file(argument,std::ios::binary);
        file.exceptions(std::ios::badbit|std::ios::failbit);
        file<<g.stop();
    } else {
        g.replay(tape);
        if (!source)
            std::cout<<g.modelSize(filter.out)<<' '<<g.read(position.first)<<' '<<g.read(selected.value)<<'\n'
                     <<g.inspect(true)<<'\n'<<g.svg();
    }
    // Resolve against the original model even if the last query hid the selection.
    auto key=g.read(selected.value);
    if (source && key>0) std::cout<<key<<'\t'<<g.modelItem(data,size_t(key-1)).label<<'\n';
}

static void listDemo(Graph& g,const std::string& action,const char* path) {
    constexpr int64_t count=1'000'000;
    auto label=g.number("chosen","选中索引");
    auto list=g.indexedList("items","项目 ",count);
    auto first=g.scrollPosition("offset",count);
    auto selected=g.lastIndex("selection");
    g.wire(list.scroll,first.in);
    g.wire(first.value,list.first);
    g.wire(list.activate,selected.in);
    g.wire(selected.value,label);
    if (action=="--list") {
        g.run("Tessel List",420,540,path);
        return;
    }
    if (action=="--list-record") {
        g.record(true);
        auto frame=[&]{g.update(420,216); std::cout<<g.inspect(true)<<'\n';};
        frame();
        g.scroll(60,110,741000);
        frame();
        g.route(CTG_DOWN,60,152);
        g.route(CTG_UP,60,152);
        frame();
        g.scroll(60,110,1);
        frame();
        g.route(CTG_TAB);
        g.route(CTG_ENTER);
        frame();
        g.route(CTG_PAGE_DOWN);
        frame();
        g.route(CTG_ARROW_DOWN);
        g.route(CTG_ARROW_DOWN,0,0,CTG_REPEAT);
        g.route(CTG_ARROW_DOWN,0,0,CTG_REPEAT);
        g.route(CTG_ENTER);
        frame(); // Publish the new destination before dispatching its activation.
        frame();
        g.route(CTG_PAGE_UP);
        frame();
        g.route(CTG_LIST_HOME);
        frame();
        g.route(CTG_LIST_END);
        frame();
        g.route(CTG_ARROW_UP);
        g.route(CTG_SPACE);
        frame();
        g.scroll(60,110,INT32_MAX);
        frame();
        g.invoke("items/rows/999999");
        frame();
        g.scroll(60,110,INT32_MIN);
        frame();
        std::ofstream file(path,std::ios::binary);
        file.exceptions(std::ios::badbit|std::ios::failbit);
        file<<g.stop();
    } else {
        std::ifstream file(path,std::ios::binary);
        g.replay(std::string(std::istreambuf_iterator<char>(file),{}));
        std::cout<<g.read(first.value)<<' '<<g.read(selected.value)<<'\n'<<g.inspect(true)<<'\n'<<g.svg();
    }
}

int main(int argc,char** argv) try {
    Graph g;
    std::string arg=argc>1?argv[1]:"";
    const char* recording=nullptr;
    if (((argc==6 && arg=="--search") || ((argc==6 || argc==7) && arg=="--search-pick")) &&
        std::string_view(argv[argc-2])=="--record") {
        recording=argv[argc-1];
        argc-=2;
    }
    if ((argc==4 || argc==5) && arg=="--search-pick") {
        searchDemo(g,arg,argv[3],argv[2],recording,argc==5 ? resultRank(argv[4]) : 1);
        return 0;
    }
    if (((argc==3 || argc==4) && (arg=="--search" || arg=="--search-replay")) ||
        (argc==3 && arg=="--search-record")) {
        searchDemo(g,arg,argv[2],argc==4 ? argv[3] : nullptr,recording);
        return 0;
    }
    if (argc==3 && (arg=="--text" || arg=="--text-record" || arg=="--text-replay")) {
        textDemo(g,arg,argv[2]);
        return 0;
    }
    if (argc==3 && (arg=="--list" || arg=="--list-record" || arg=="--list-replay")) {
        listDemo(g,arg,argv[2]);
        return 0;
    }
    auto a=g.panel("left","计数器 A");
    auto b=g.panel("right","计数器 B",10);
    auto reset=g.button("reset","全部重置");
    g.wire(reset,a.reset);
    g.wire(reset,b.reset);
    if (arg=="--debug") {
        auto monitor=g.number("monitor","监测值");
        g.wire(a.value,monitor);
        g.button("alternate","备用重置");
        debug(g);
        return 0;
    }
    if (arg=="--replay" && argc==3) {
        std::ifstream file(argv[2],std::ios::binary);
        g.replay(std::string(std::istreambuf_iterator<char>(file),{}));
    } else if (arg=="--record" && argc==3) {
        g.record(true);
        auto frame=[&] { g.update(420,440); std::cout<<g.inspect(true)<<'\n'; };
        frame();
        g.route(CTG_DOWN,60,150);
        g.route(CTG_UP,60,150);
        frame();
        g.route(CTG_TAB);
        g.route(CTG_SPACE);
        frame();
        g.invoke("reset");
        frame();
        g.invoke("left/plus");
        g.invoke("left/plus");
        frame();
        std::ofstream file(argv[2],std::ios::binary);
        file.exceptions(std::ios::badbit|std::ios::failbit);
        file<<g.stop();
    } else if (argc==2) { g.run("Tessel Panels",420,440,argv[1]); return 0; }
    else { std::cerr<<"flow_cpp <font> | --record file | --replay file | --debug | --list <font> | --list-record file | --list-replay file | --text <font> | --text-record file | --text-replay file | --search <font> [lines.txt [--record tape]] | --search-pick lines.txt query [rank] [--record tape] | --search-record file | --search-replay tape [lines.txt]\n"; return 2; }
    std::cout<<g.read(a.value)<<' '<<g.read(b.value)<<'\n'<<g.inspect(true)<<'\n'<<g.svg();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
