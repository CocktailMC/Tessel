#include <tessel/fast.hpp>
#include <tessel/recording.hpp>
#ifdef TESSEL_FAST_GUI
#include <tessel/fast_native.hpp>
#endif
#include "../examples/lemon_catalog.hpp"
#include <algorithm>
#include <chrono>
#include <mutex>
#include <thread>
#include <charconv>
#include <fstream>
#include <iostream>
#include <map>
#include <string_view>

using namespace tessel;
namespace {
// A file path is a host capability, never a Fast Lang expression. Catalog
// positions change when Lemon adds an instance. Retain IDs by exact name.
struct CatalogKeys {
    std::mutex mutex;
    std::map<std::string,std::uint32_t> ids;
    ListModel read(const std::filesystem::path& path,std::stop_token stop) {
        lemon::Catalog data(ListModel::fromFile(path,stop),stop);
        std::vector<ListItem> items;
        items.reserve(data.instances.size());
        std::lock_guard guard(mutex);
        for (auto& entry:data.instances) {
            if (stop.stop_requested()) return {};
            if (ids.size()>=UINT32_MAX) throw std::length_error("too many catalog keys");
            auto key=ids.try_emplace(entry.name,std::uint32_t(ids.size()+1)).first->second;
            if (!entry.label.empty() && entry.label!=entry.name) entry.name+="    /    "+entry.label;
            items.push_back({key,std::move(entry.name)});
        }
        return ListModel(std::move(items));
    }
};
int integer(std::string_view s,int min,int max) {
    int value;
    auto [ptr,ec]=std::from_chars(s.data(),s.data()+s.size(),value);
    if (ec!=std::errc{} || ptr!=s.data()+s.size() || value<min || value>max)
        throw std::invalid_argument("numeric argument out of range");
    return value;
}
void edit(Column& view,TextEdit input) {
    if (!view.editText(std::move(input)))
        throw std::invalid_argument("text edit requires an available focused field");
}
void press(Column& view,const std::string& key) {
    if (key=="Find") {
        if (!view.focusSearch()) throw std::invalid_argument("Find has no available search target");
        return;
    }
    static const std::map<std::string_view,InputKind> navigation{
        {"Esc",InputKind::Cancel},{"Tab",InputKind::Tab},{"ShiftTab",InputKind::Tab},
        {"Enter",InputKind::Enter},{"Space",InputKind::Space},{"Up",InputKind::ArrowUp},
        {"Down",InputKind::ArrowDown},{"Home",InputKind::ListHome},{"End",InputKind::ListEnd},
        {"PageUp",InputKind::PageUp},{"PageDown",InputKind::PageDown},
        {"Back",InputKind::Back},{"Forward",InputKind::Forward}};
    // Each CLI action publishes its view before the next key. Down has
    // already resolved the list focus when Home or End arrives.
    if (auto it=navigation.find(key); it!=navigation.end() &&
        ((key!="Home" && key!="End") || !view.focusedField())) {
        view.route({it->second,0,0,key=="ShiftTab"});
        return;
    }
    static const std::map<std::string_view,EditKind> moves{
        {"Home",EditKind::Home},{"End",EditKind::End},{"Left",EditKind::Left},{"Right",EditKind::Right},
        {"SegmentLeft",EditKind::SegmentLeft},{"SegmentRight",EditKind::SegmentRight}};
    static const std::map<std::string_view,EditKind> commands{
        {"SelectAll",EditKind::SelectAll},{"Backspace",EditKind::Backspace},{"Delete",EditKind::DeleteForward},
        {"Undo",EditKind::Undo},{"Redo",EditKind::Redo}};
    constexpr std::string_view prefix="Shift";
    std::string_view move=key;
    const bool shift=move.starts_with(prefix);
    if (shift) move.remove_prefix(prefix.size());
    if (auto it=moves.find(move); it!=moves.end())
        edit(view,{it->second,{},-1,0,shift});
    else if (auto cmd=commands.find(key); cmd!=commands.end()) edit(view,{cmd->second});
    else throw std::invalid_argument("unknown key: "+key);
}
}
int main(int argc,char** argv) try {
    if (argc<2 || std::string_view(argv[1])=="--help") {
        std::cout<<"tessel-fast FILE.fast [--check|--svg|--inspect|--run FONT] [--size W H]\n"
                   "    [--click ID]... [--time MS] [--reduce-motion] [--asset NAME PATH]...\n"
                   "    [--go PAGE] [--key NAME] [--notify TEXT] [--advance MS] [--tap X Y]\n"
                   "    [--theme NAME] [--progress FIELD 0..100] [--query SEARCHBOX TEXT]\n"
                   "    [--type TEXT] [--compose PREEDIT (headless only)]\n"
                   "    [--catalog SOURCE PATH] [--lines SOURCE PATH] [--wait] [--scroll LIST LINES]\n"
                   "    [--set FIELD TEXT] [--display FONT] [--serif FONT] [--mono FONT]\n"
                   "    [--resize W H]... [--record NEW.tape | --replay FILE.tape] (headless only)\n"
                   "Use --key Find to focus search and select its text. --type replaces the selection.\n"
                   "Use SelectAll, Backspace, Delete, Undo or Redo to edit text.\n"
                   "Prefix Left, Right, Home, End, SegmentLeft or SegmentRight with Shift to extend a selection.\n"
                   "Recordings include text, preedit and list data. Replay uses the recorded size and inputs.\n";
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
    bool reduce=false,sized=false,window=false;
    std::filesystem::path record,replay;
    std::vector<std::pair<std::string,std::string>> initial;
    struct Action { std::string op, key, value; };
    std::vector<Action> actions;
    for (int i=2;i<argc;++i) {
        std::string opt=argv[i];
        auto next=[&]() -> std::string {
            if (++i>=argc) throw std::invalid_argument("missing argument to "+opt);
            return argv[i];
        };
        if (opt=="--size") { sized=true; width=integer(next(),1,16384); height=integer(next(),1,16384); }
        else if (opt=="--check" || opt=="--inspect" || opt=="--svg") mode=opt;
        else if (opt=="--time") ms=integer(next(),0,3600000);
        else if (opt=="--run") { window=true; mode=opt; font=next(); }
        else if (opt=="--record" || opt=="--replay") {
            if (!record.empty() || !replay.empty())
                throw std::invalid_argument("specify only one --record or --replay");
            auto path=next();
            if (path.empty()) throw std::invalid_argument("empty recording path");
            (opt=="--record" ? record : replay)=path;
        }
        else if (opt=="--display") display=next();
        else if (opt=="--serif") serif=next();
        else if (opt=="--mono") mono=next();
        else if (opt=="--wait") actions.push_back({opt,{},{}});
        else if (opt=="--catalog" || opt=="--lines" || opt=="--scroll" || opt=="--resize" ||
                 opt=="--progress" || opt=="--query" || opt=="--tap") actions.push_back({opt,next(),next()});
        else if (opt=="--set") initial.push_back({next(),next()});
        else if (opt=="--asset") { auto id=next(); files[id]=next(); }
        else if (opt=="--reduce-motion") reduce=true;
        else if (opt=="--click" || opt=="--theme" || opt=="--go" || opt=="--notify" ||
                 opt=="--advance" || opt=="--key" || opt=="--type" || opt=="--compose")
            actions.push_back({opt,next(),{}});
        else throw std::invalid_argument("unknown option "+opt);
    }
    auto output=[&]() {
        if (mode=="--inspect") return view.inspect(true)+'\n';
        if (mode=="--svg") return fast::svg(scene.sample(ms,reduce),files);
        return scene.name()+" OK, "+std::to_string(view.snapshot().rows.size())+" widgets\n";
    };
    if (window && (!record.empty() || !replay.empty()))
        throw std::invalid_argument("--record and --replay require headless mode");
    if (!replay.empty()) {
        if (sized || !initial.empty() || !actions.empty())
            throw std::invalid_argument("--replay uses recorded inputs and size only");
        view.replay(loadRecording(replay));
        if (view.pending()) throw std::invalid_argument("recording lacks a final view");
        std::cout<<output();
        return 0;
    }
    if (!record.empty()) {
        if (std::filesystem::exists(std::filesystem::symlink_status(record)))
            throw std::runtime_error("cannot save recording, use a new path");
        view.record(true);
    }
    // --set initializes the first batch regardless of its position among actions.
    for (const auto& [key,value]:initial) scene.graph().set(scene.text(key),value);
    view.update(width,height);
    std::uint64_t clock=0;
    struct Binding {
        std::filesystem::path path;
        std::shared_ptr<CatalogKeys> catalog;
    };
    std::map<std::string,Binding> bindings;
    for (const auto& [op,key,value]:actions) {
        if (op=="--catalog" || op=="--lines") {
            auto [it,fresh]=bindings.try_emplace(key);
            auto& binding=it->second;
            const bool catalog=op=="--catalog";
            std::filesystem::path path(value);
            // Catalog names identify instances across exports of one source.
            // Line numbers only identify rows within the same text file.
            if (!fresh && (catalog!=bool(binding.catalog) || (!catalog && path!=binding.path))) {
                scene.setItems(key,{});
                view.update(width,height); // retire selection and focus before reusing IDs
                binding.catalog.reset();
            }
            if (catalog && !binding.catalog) binding.catalog=std::make_shared<CatalogKeys>();
            binding.path=path;
            scene.loadAsync(key,[path,catalog=binding.catalog](std::stop_token stop) {
                return catalog ? catalog->read(path,stop) : ListModel::fromFile(path,stop);
            });
        } else if (op=="--resize") {
            if (mode=="--run") throw std::invalid_argument("--resize requires headless mode");
            width=integer(key,1,16384);
            height=integer(value,1,16384);
        } else if (op=="--scroll") {
            const auto& rows=view.snapshot().rows;
            auto row=std::ranges::find_if(rows,[&](const auto& r){
                return r.position && r.canInvoke() && r.key.starts_with(key+"/");
            });
            if (row==rows.end()) throw std::invalid_argument("unavailable ListView: "+key);
            auto b=row->bounds;
            view.route({InputKind::Scroll,b.x+b.w/2,b.y+b.h/2,false,false,integer(value,INT32_MIN,INT32_MAX)});
        } else if (op=="--theme") scene.setTheme(key);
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
        } else if (op=="--key") press(view,key);
        else if (op=="--type") {
            if (key.empty()) throw std::invalid_argument("--type requires nonempty text");
            edit(view,{EditKind::Insert,key});
        } else if (op=="--compose") {
            if (mode=="--run") throw std::invalid_argument("--compose requires headless mode");
            edit(view,{EditKind::Compose,key});
        } else if (op=="--tap") {
            auto x=float(integer(key,0,width-1)),y=float(integer(value,0,height-1));
            view.route({InputKind::Down,x,y});
            view.route({InputKind::Up,x,y});
        } else if (op=="--query") {
            const auto& rows=view.snapshot().rows;
            auto row=std::ranges::find(rows,key,&RowSnapshot::key);
            if (row==rows.end() || row->role!=Role::TextField || !view.focus(row->id))
                throw std::invalid_argument("unavailable SearchBox: "+key);
            edit(view,{EditKind::SelectAll});
            edit(view,{value.empty() ? EditKind::Backspace : EditKind::Insert,value});
        } else if (op!="--wait" && !view.invoke(key)) throw std::invalid_argument("unavailable action: "+key);
        view.update(width,height);
        if (mode!="--run" || op=="--wait") {
            while (scene.graph().runningTasks() || scene.graph().pending()) {
                if (scene.graph().pending()) view.update(width,height);
                else std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            if ((op=="--catalog" || op=="--lines") && scene.graph().read(scene.state(key+".Failed")))
                throw std::runtime_error("failed to load source: "+key);
        }
    }
    if (mode=="--run") {
#ifdef TESSEL_FAST_GUI
        fast::run(scene,width,height,{font,display,serif,mono,files,reduce});
#else
        throw std::runtime_error("native windows require TESSEL_BUILD_GUI=ON");
#endif
    } else {
        auto result=output();
        if (!record.empty()) saveNewRecording(record,scene.graph().stopRecording());
        std::cout<<result;
    }
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
