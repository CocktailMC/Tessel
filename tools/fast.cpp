#include <tessel/fast.hpp>
#ifdef TESSEL_FAST_GUI
#include <tessel/fast_native.hpp>
#endif
#include <algorithm>
#include <charconv>
#include <fstream>
#include <iostream>

using namespace tessel;
namespace {
int integer(std::string_view s,int min,int max) {
    int value;
    auto [ptr,ec]=std::from_chars(s.data(),s.data()+s.size(),value);
    if (ec!=std::errc{} || ptr!=s.data()+s.size() || value<min || value>max)
        throw std::invalid_argument("numeric argument out of range");
    return value;
}
}
int main(int argc,char** argv) try {
    if (argc<2 || std::string_view(argv[1])=="--help") {
        std::cout<<"tessel-fast FILE.fast [--check|--svg|--inspect|--run FONT] [--size W H]\n"
                   "    [--click ID]... [--time MS] [--reduce-motion] [--asset NAME PATH]...\n"
                   "    [--go PAGE] [--key NAME] [--notify TEXT] [--advance MS] [--tap X Y]\n"
                   "    [--theme NAME] [--progress FIELD 0..100] [--query SEARCHBOX TEXT]\n"
                   "    [--set FIELD TEXT] [--display FONT] [--serif FONT] [--mono FONT]\n";
        return argc<2 ? 2 : 0;
    }
    std::ifstream file(argv[1],std::ios::binary|std::ios::ate);
    if (!file || file.tellg()<0 || file.tellg()>1024*1024) throw std::runtime_error("invalid source file or exceeds 1 MiB");
    std::string source(std::size_t(file.tellg()),'\0');
    if (!file.seekg(0).read(source.data(),source.size())) throw std::runtime_error("cannot read source");
    fast::Scene scene(source);
    auto& view=scene.column();
    std::string mode="--check",font,display,serif,mono;
    fast::Assets files;
    int width=1440,height=900,ms=120000;
    bool reduce=false;
    struct Action { std::string op, key, value; };
    std::vector<Action> actions;
    for (int i=2;i<argc;++i) {
        std::string opt=argv[i];
        auto next=[&]() -> std::string {
            if (++i>=argc) throw std::invalid_argument("missing argument to "+opt);
            return argv[i];
        };
        if (opt=="--size") { width=integer(next(),1,16384); height=integer(next(),1,16384); }
        else if (opt=="--check" || opt=="--inspect" || opt=="--svg") mode=opt;
        else if (opt=="--time") ms=integer(next(),0,3600000);
        else if (opt=="--run") { mode=opt; font=next(); }
        else if (opt=="--display") display=next();
        else if (opt=="--serif") serif=next();
        else if (opt=="--mono") mono=next();
        else if (opt=="--progress" || opt=="--query" || opt=="--tap") actions.push_back({opt,next(),next()});
        else if (opt=="--set") { auto id=next(); scene.graph().set(scene.text(id),next()); }
        else if (opt=="--asset") { auto id=next(); files[id]=next(); }
        else if (opt=="--reduce-motion") reduce=true;
        else if (opt=="--click" || opt=="--theme" || opt=="--go" || opt=="--notify" ||
                 opt=="--advance" || opt=="--key") actions.push_back({opt,next(),{}});
        else throw std::invalid_argument("unknown option "+opt);
    }
    view.update(width,height);
    std::uint64_t clock=0;
    const std::map<std::string,InputKind> keys{
        {"Esc",InputKind::Cancel},{"Tab",InputKind::Tab},{"ShiftTab",InputKind::Tab},
        {"Enter",InputKind::Enter},{"Space",InputKind::Space},{"Up",InputKind::ArrowUp},
        {"Down",InputKind::ArrowDown},{"Home",InputKind::ListHome},{"End",InputKind::ListEnd},
        {"Back",InputKind::Back},{"Forward",InputKind::Forward}};
    for (const auto& [op,key,value]:actions) {
        if (op=="--theme") scene.setTheme(key);
        else if (op=="--progress") scene.setProgress(key,integer(value,0,100));
        else if (op=="--go") scene.navigate(key);
        else if (op=="--notify") scene.notify(key);
        else if (op=="--advance") {
            if (mode=="--run") throw std::invalid_argument("--advance requires headless mode");
            auto end=clock+integer(key,0,3600000);
            while (clock<end) {
                auto wait=scene.advanceTime(clock);
                if (wait<0 || clock+wait>end) { clock=end; break; }
                clock+=wait;
                if (wait) scene.advanceTime(clock);
                view.update(width,height);
            }
        } else if (op=="--key") {
            if (!keys.contains(key)) throw std::invalid_argument("unknown key: "+key);
            view.route({keys.at(key),0,0,key=="ShiftTab"});
        } else if (op=="--tap") {
            auto x=float(integer(key,0,width-1)),y=float(integer(value,0,height-1));
            view.route({InputKind::Down,x,y});
            view.route({InputKind::Up,x,y});
        } else if (op=="--query") {
            const auto& rows=view.snapshot().rows;
            auto row=std::ranges::find(rows,key,&RowSnapshot::key);
            if (row==rows.end() || row->role!=Role::TextField || !view.focus(row->id))
                throw std::invalid_argument("unavailable SearchBox: "+key);
            view.editText({EditKind::SelectAll});
            view.editText({value.empty() ? EditKind::Backspace : EditKind::Insert,value});
        } else if (!view.invoke(key)) throw std::invalid_argument("unavailable action: "+key);
        view.update(width,height);
    }
    if (mode=="--run") {
#ifdef TESSEL_FAST_GUI
        fast::run(scene,width,height,{font,display,serif,mono,files,reduce});
#else
        throw std::runtime_error("native windows require TESSEL_BUILD_GUI=ON");
#endif
    } else if (mode=="--inspect") std::cout<<view.inspect(true)<<'\n';
    else if (mode=="--svg") std::cout<<fast::svg(scene.sample(ms,reduce),files);
    else std::cout<<scene.name()<<" OK, "<<view.snapshot().rows.size()<<" widgets\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
