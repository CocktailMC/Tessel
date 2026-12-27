#include <tessel/layout.hpp>
#include <cstdlib>
using namespace tessel;
void expect(bool b) { if (!b) std::abort(); }
int main() {
    Measure m=[](char32_t a,char32_t b) {
        int k=a=='A' && b=='V' ? -1 : 0;
        return Metrics{(b>127 ? 4 : 2)+k,k};
    };
    auto l=layout("AV中文\r\n\n",7,m,Align::right);
    expect(l.size()==4 && l[0].glyphs[1].x==1 && l[1].glyphs[0].x==3);
    expect(l[2].glyphs.empty() && l[3].glyphs.empty());
    expect(layout("a abc",6,m)[1].glyphs.size()==3);
    expect(layout("abcd",3,m).size()==4);
    expect(layout("😀",8,m,Align::center)[0].glyphs[0].x==2);
    expect(layout("\xed\xa0\x80",4,m)[0].glyphs[0].code==0xfffd);
    expect(layout("AV",2,m)[1].width==2);
    int measured=0, emitted=0;
    layoutLines(std::string(1000000,'a'),10,[&](char32_t a,char32_t b) {
        ++measured;
        return m(a,b);
    },Align::left,[&](Line&& line) {
        expect(line.glyphs.size()==5);
        return ++emitted<2;
    });
    // A wrapping glyph can be measured twice to reset kerning at the line start.
    expect(measured<=12 && emitted==2);
    expect(layout("a\tb",20,m)[0].glyphs.size()==6);
    expect(layout("ab cd",6,m)[1].glyphs.size()==2);
}
