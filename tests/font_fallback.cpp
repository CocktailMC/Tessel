#include "editor.hpp"
#include "font.hpp"
#include "window.hpp"
#include <iostream>

using namespace tessel;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)
namespace {
// Exercise the actual SDL_ttf rasterizer without a display or GPU.
struct Capture final : Renderer {
    std::size_t uploads=0;
    std::shared_ptr<Texture> upload(SDL_Surface* s) override {
        bool ink=false;
        for (int y=0;y<s->h && !ink;++y) for (int x=0;x<s->w;++x) {
            Uint8 r,g,b,a;
            CHECK(SDL_ReadSurfacePixel(s,x,y,&r,&g,&b,&a));
            if (a) { ink=true; break; }
        }
        CHECK(ink);
        ++uploads;
        auto result=std::make_shared<Texture>();
        result->w=s->w;
        result->h=s->h;
        return result;
    }
    void begin(int,int) override {}
    void fill(ct_rect,uint32_t,float) override {}
    void glyph(ct_rect,ct_rect,uint32_t,std::shared_ptr<Texture>) override {}
    void present() override {}
    void probe(SDL_Rect,int*) override {}
};

int advance(TTF_Font* face,char32_t cp) {
    int width;
    CHECK(TTF_FontHasGlyph(face,cp));
    CHECK(TTF_GetGlyphMetrics(face,cp,nullptr,nullptr,nullptr,nullptr,&width));
    return width;
}
void verify(const char* latin,const char* cjk,const char* emoji,int px) {
    auto open=[&](const char* path) {
        auto face=std::unique_ptr<TTF_Font,decltype(&TTF_CloseFont)>(
            TTF_OpenFont(path,float(px)),TTF_CloseFont);
        if (!face) throw std::runtime_error(SDL_GetError());
        return face;
    };
    auto a=open(latin), b=open(cjk), c=open(emoji);
    CHECK(!TTF_FontHasGlyph(a.get(),U'你') && !TTF_FontHasGlyph(a.get(),U'🍵'));
    CHECK(!TTF_FontHasGlyph(b.get(),U'🍵'));
    int first=advance(a.get(),U'A'), second=advance(b.get(),U'你'), third=advance(c.get(),U'🍵');
    Capture target;
    auto primary=detail::fontPaths(latin,"");
    detail::Font plain(primary,px);
    CHECK(plain.measure(0,U'你').advance==advance(a.get(),U'?'));
    CHECK(plain.image(target,U'🍵').texture==plain.image(target,U'?').texture);

#ifdef _WIN32
    constexpr char sep=';';
#else
    constexpr char sep=':';
#endif
    auto paths=detail::fontPaths(latin,std::string(latin)+sep+sep+cjk+sep+cjk+sep+emoji+sep);
    CHECK(paths.size()==3 && paths[1]==cjk && paths[2]==emoji);
    paths.insert(paths.begin()+1,std::string(latin)+".missing");
    detail::Font font(paths,px);
    CHECK(font.lineSkip()==plain.lineSkip());
    CHECK(font.measure(0,U'A').advance==first);
    CHECK(font.measure(U'A',U'V').kern==plain.measure(U'A',U'V').kern);
    CHECK(font.measure(U'A',U'你').advance==second && font.measure(U'你',U'🍵').advance==third);
    CHECK(font.measure(U'你',U'A').kern==0 && font.measure(U'A',U'你').kern==0);
    // U+0041 and U+4E41 share the same measurement bucket. Resolving
    // the previous scalar must not change the current glyph.
    CHECK(font.measure(U'A',U'\u4e41').advance==advance(b.get(),U'\u4e41'));
    CHECK(font.measure(U'\u4e41',U'A').advance==first);
    CHECK(font.image(target,U'\U0010fffd').texture==font.image(target,U'?').texture);
    auto chinese=font.image(target,U'你');
    auto cup=font.image(target,U'🍵');
    CHECK(chinese.offset==TTF_GetFontAscent(a.get())-TTF_GetFontAscent(b.get()));
    CHECK(cup.offset==TTF_GetFontAscent(a.get())-TTF_GetFontAscent(c.get()));
    CHECK(cup.texture!=chinese.texture && cup.texture!=font.image(target,U'?').texture);
    CHECK(cup.texture==font.image(target,U'🍵').texture && target.uploads==4);

    auto measure=[&](char32_t prev,char32_t cp){return font.measure(prev,cp);};
    detail::Advance metrics=[&](int size,char32_t prev,char32_t cp){
        CHECK(size==px);
        return measure(prev,cp).advance;
    };
    int width=first+second+third;
    auto lines=layout("A你🍵",width-1,measure);
    CHECK(lines.size()==2 && lines[0].width==first+second && lines[1].width==third);
    CHECK(detail::fitLine("A你🍵",float(width),px,metrics)=="A你🍵");
    CHECK(detail::fitLine("A你🍵",float(width-1),px,metrics)!="A你🍵");
    auto label="A你"+std::string(256,'x')+"🍵";
    auto captionWidth=first+second+metrics(px,U'你',U'…')+metrics(px,U'…',U'🍵');
    CHECK(detail::fitCaption(label,{"A你","A"},float(captionWidth),px,metrics)=="A你…🍵");
    CHECK(detail::fitCaption(label,{"A你","A"},float(captionWidth-1),px,metrics)=="A你…");
    LineCaption count{"匹配 1234 行，共 5678 行","1234/5678",{"1234 行","1234"}};
    auto digits=metrics(px,0,U'1')+metrics(px,U'1',U'2')+metrics(px,U'2',U'3')+metrics(px,U'3',U'4');
    CHECK(detail::fitCaption(count.title,count,float(digits),px,metrics)=="1234");
    auto smaller=detail::fitCaption(count.title,count,float(digits-1),px,metrics);
    CHECK(smaller=="…" || smaller.empty());
    Graph g;
    Column ui(g,{0,0});
    ui.textField("query","搜索","A你🍵",{80,px});
    ui.update(400,100);
    ui.route({InputKind::Tab});
    auto& row=ui.update(400,100).rows.at(0);
    auto field=detail::layoutField(row,metrics);
    CHECK(field.x(3)==field.line.x+width);
    CHECK(field.hit(field.line.x+first+second+1)==2 && field.hit(field.x(3)-1)==3);

    auto preview=row;
    preview.focused=false;
    preview.bounds.w=px*14+22;
    preview.text="AV你…"+std::string(80,'x')+"A你🍵Z";
    preview.editor=TextView{88,88};
    auto line=detail::layoutField(preview,metrics);
    CHECK(line.gap && line.visible.starts_with("AV你…") && line.visible.ends_with("你🍵Z"));
    CHECK(line.hit(line.x(1))==1 && line.hit(line.x(87))==87 && line.hit(line.x(88))==88);
    line.reveal(preview,87,metrics);
    CHECK(!line.gap && line.visible.ends_with("你🍵Z") && line.hit(line.x(87))==87);

    for (char32_t cp=0x4e00;cp<0x5400;++cp) font.measure(0,cp);
    CHECK(font.image(target,U'🍵').texture==cup.texture && target.uploads==4);

    // A single LRU covers the entire font chain. An in-flight image
    // remains valid after eviction and is uploaded anew on the next draw.
    auto before=target.uploads;
    for (char32_t cp=0x4e00;cp<0xa000 && target.uploads<before+1024;++cp)
        font.image(target,cp);
    CHECK(target.uploads==before+1024 && cup.texture->w>0);
    CHECK(font.image(target,U'🍵').texture!=cup.texture);
}
}
int main(int argc,char** argv) {
    if (argc!=4) {
        std::cerr<<"font_fallback_test LATIN_FONT CJK_FONT EMOJI_FONT\n";
        return 2;
    }
    if (!TTF_Init()) { std::cerr<<SDL_GetError()<<'\n'; return 1; }
    try {
        for (int px:{16,32}) verify(argv[1],argv[2],argv[3],px);
        // A wide or differently shaped face can exceed the budget after
        // estimation. Measure the actual fallback surface before upload.
        std::string mixed;
        for (int i=0;i<512;++i) mixed+="你WW界";
        for (int px:{32,128}) {
            std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> image(
                detail::typeset(argv[1],argv[2],px,0,mixed.c_str(),0xffffff),SDL_DestroySurface);
            CHECK(image && image->w>0 && image->w<=16384 && image->h>0 && image->h<=2048);
            CHECK(std::int64_t(image->w)*image->h<=4194304);
        }
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        TTF_Quit();
        return 1;
    }
    TTF_Quit();
}
