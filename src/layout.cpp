#include "utf8.hpp"
#include <tessel/layout.hpp>
#include <algorithm>

namespace tessel {
namespace {
bool latin(char32_t c) {
    return (c>=U'a' && c<=U'z') || (c>=U'A' && c<=U'Z') ||
           (c>=U'0' && c<=U'9') || c==U'\'' || c==U'_';
}
}

void layoutLines(std::string_view bytes,int width,const Measure& measure,Align align,const LineSink& sink) {
    width=std::max(1,width);
    Line line;
    char32_t prev=0;
    auto emit=[&] {
        int extra=std::max(0,width-line.width);
        int shift=align==Align::right ? extra : align==Align::center ? extra/2 : 0;
        for (auto& g:line.glyphs) g.x+=shift;
        if (!sink(std::move(line))) return false;
        line.glyphs.clear();
        line.width=0;
        prev=0;
        return true;
    };
    while (!bytes.empty()) {
        auto cp=detail::nextScalar(bytes);
        if (cp==U'\r' || cp==U'\n') {
            if (cp==U'\r' && bytes.starts_with('\n')) bytes.remove_prefix(1);
            if (!emit()) return;
            continue;
        }
        // Only look ahead far enough to decide whether this ASCII word fits.
        if (prev && !latin(prev) && latin(cp)) {
            auto rest=bytes;
            auto a=prev,b=cp;
            long long total=line.width;
            while (latin(b)) {
                total+=measure(a,b).advance;
                if (total>width) {
                    if (!emit()) return;
                    break;
                }
                if (rest.empty()) break;
                a=b;
                b=detail::nextScalar(rest);
            }
        }
        int repeats=cp==U'\t' ? 4 : 1;
        if (cp==U'\t') cp=U' ';
        while (repeats--) {
            auto m=measure(prev,cp);
            if (prev && m.advance>width-line.width) {
                if (cp==U' ') continue;
                if (!emit()) return;
                m=measure(0,cp);
            }
            line.glyphs.push_back({cp,line.width+m.kern});
            line.width+=m.advance;
            prev=cp;
        }
    }
    emit();
}

std::vector<Line> layout(std::string_view bytes,int width,const Measure& measure,Align align) {
    std::vector<Line> lines;
    layoutLines(bytes,width,measure,align,[&](Line&& line) {
        lines.push_back(std::move(line));
        return true;
    });
    return lines;
}
}
