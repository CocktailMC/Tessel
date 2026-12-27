#include <tessel/flow.hpp>
#include <fstream>
#include <iostream>
#include <sstream>
#include <iomanip>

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

int main(int argc,char** argv) try {
    Graph g;
    auto a=g.panel("left","计数器 A");
    auto b=g.panel("right","计数器 B",10);
    auto reset=g.button("reset","全部重置");
    g.wire(reset,a.reset);
    g.wire(reset,b.reset);
    std::string arg=argc>1?argv[1]:"";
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
    else { std::cerr<<"flow_cpp <font> | --record file | --replay file | --debug\n"; return 2; }
    std::cout<<g.read(a.value)<<' '<<g.read(b.value)<<'\n'<<g.inspect(true)<<'\n'<<g.svg();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
