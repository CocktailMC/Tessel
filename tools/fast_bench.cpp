#include <tessel/fast.hpp>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>

int main(int argc,char** argv) try {
    if (argc!=2) throw std::invalid_argument("usage: fast_bench FILE.fast");
    std::ifstream file(argv[1],std::ios::binary);
    tessel::fast::Scene scene(std::string{std::istreambuf_iterator<char>(file),{}});
    scene.column().update(1440,900);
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
