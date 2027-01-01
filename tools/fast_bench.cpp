#include <tessel/fast.hpp>
#include <algorithm>
#include <chrono>
#include <charconv>
#include <fstream>
#include <iostream>

namespace {
// Multiplication by an odd number permutes the 32-bit key space.
std::uint32_t sparseKey(std::uint32_t i) { return i*2654435761u; }

void benchmarkPicks(tessel::fast::Scene& scene,int count) {
    auto& ui=scene.column();
    const auto& rows=ui.update(1440,900).rows;
    auto first=std::ranges::find(rows,"instances/"+std::to_string(sparseKey(1)),&tessel::RowSnapshot::key);
    if (first==rows.end() || !ui.focus(first->id)) throw std::logic_error("expected Lemon instance library");
    ui.route({tessel::InputKind::ListEnd});
    ui.update(1440,900);
    auto nodes=scene.graph().stats().nodes;
    std::vector<double> times;
    for (int i=0;i<101;++i) {
        // Alternate two different rows, including the first uncached pick.
        auto line=count-i%2;
        auto key=sparseKey(line);
        auto id="instances/"+std::to_string(key);
        auto begin=std::chrono::steady_clock::now();
        if (!ui.invoke(id)) throw std::logic_error("missing row on last page");
        ui.update(1440,900);
        std::chrono::duration<double,std::micro> elapsed=std::chrono::steady_clock::now()-begin;
        times.push_back(elapsed.count());
        if (scene.page()!="Home" || scene.graph().read(scene.state("instances.Key"))!=key ||
            scene.graph().read(scene.text("instances.Selected"))!="Instance "+std::to_string(line-1) ||
            scene.graph().stats().nodes!=nodes) throw std::logic_error("incorrect instance selection");
        scene.navigate("Library");
        ui.update(1440,900);
    }
    auto firstPick=times.front();
    std::ranges::sort(times);
    std::cout<<count<<" sparse keys, "<<nodes<<" nodes, invoke+update first "<<firstPick
             <<" us, median "<<times[50]<<" us, p95 "<<times[95]<<" us (CPU only)\n";
}
}

int main(int argc,char** argv) try {
    bool sparse=argc==4 && std::string_view(argv[2])=="--sparse";
    if (argc!=2 && !sparse && (argc!=4 || std::string_view(argv[2])!="--catalog"))
        throw std::invalid_argument("usage: fast_bench FILE.fast [--catalog N | --sparse N]");
    std::ifstream file(argv[1],std::ios::binary);
    tessel::fast::Scene scene(std::string{std::istreambuf_iterator<char>(file),{}});
    if (argc==4) {
        int count=0;
        std::string_view arg=argv[3];
        auto end=arg.data()+arg.size();
        auto [ptr,err]=std::from_chars(arg.data(),end,count);
        if (ptr!=end || err!=std::errc{} || count<1000 || count>1000000)
            throw std::invalid_argument("expected 1000..1000000 rows");
        std::vector<tessel::ListItem> items;
        items.reserve(count);
        for (int i=0;i<count;++i) {
            auto key=std::uint32_t(i+1);
            items.push_back({sparse ? sparseKey(key) : key,"Instance "+std::to_string(i)});
        }
        scene.setItems("catalog",tessel::ListModel(std::move(items)));
        scene.navigate("Library");
        if (sparse) {
            benchmarkPicks(scene,count);
            return 0;
        }
        auto& ui=scene.column();
        const auto& rows=ui.update(1440,900).rows;
        auto row=std::ranges::find(rows,"instances/1",&tessel::RowSnapshot::key);
        if (row==rows.end()) throw std::logic_error("expected Lemon instance library");
        auto b=row->bounds;
        auto visible=std::ranges::count_if(rows,[](auto& r){return r.position.has_value();});
        auto passes=ui.stats().layoutPasses;
        std::vector<double> times;
        for (int i=0;i<2000;++i) {
            auto begin=std::chrono::steady_clock::now();
            ui.route({tessel::InputKind::Scroll,b.x+10,b.y+10,false,false,i%400<200?1:-1});
            ui.update(1440,900);
            auto pic=scene.sample(i,true);
            std::chrono::duration<double,std::micro> elapsed=std::chrono::steady_clock::now()-begin;
            times.push_back(elapsed.count());
            if (pic.commands.empty() || ui.stats().layoutPasses!=passes || ui.stats().generated!=1)
                throw std::logic_error("expected one new label without relayout");
        }
        std::ranges::sort(times);
        std::cout<<count<<" items, "<<visible<<" visible, "<<scene.graph().stats().nodes
                 <<" nodes, scroll+update+sample median "<<times[1000]<<" us, p95 "<<times[1900]<<" us (CPU only)\n";
    } else scene.column().update(1440,900);
    auto n=scene.sample(120000,true).commands.size();
    constexpr int iterations=2000;
    std::vector<double> samples;
    for (int round=0;round<7;++round) {
        auto begin=std::chrono::steady_clock::now();
        for (int i=0;i<iterations;++i) {
            auto picture=scene.sample(120000+round*iterations+i,true);
            if (picture.commands.size()!=n) throw std::runtime_error("expected a stable scene");
        }
        std::chrono::duration<double,std::micro> us=std::chrono::steady_clock::now()-begin;
        samples.push_back(us.count()/iterations);
    }
    std::ranges::sort(samples);
    std::cout<<n<<" commands, median "<<samples[3]<<" us/sample (CPU only)\n";
} catch(const std::exception& ex) {
    std::cerr<<ex.what()<<'\n';
    return 1;
}
