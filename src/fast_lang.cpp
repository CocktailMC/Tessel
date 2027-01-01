#include "fast_internal.hpp"
#include "utf8.hpp"

#include <algorithm>
#include <charconv>
#include <set>

namespace tessel::fast::internal {
bool Widget::button() const {
    using enum Kind;
    return kind==Button || kind==Primary || kind==Tab || kind==IconButton ||
           kind==Choice || kind==Card || kind==Switch || kind==Avatar || kind==Link;
}

namespace {
constexpr std::string_view types[]={
    "Text","Rule","Panel","Image","Button","Tab","IconButton","Primary","Choice",
    "Card","Status","Badge","Avatar","Progress","Switch","Ruler","Marker","Link"
};
constexpr std::string_view motions[]={
    "None","Fade","Rise","Drop","SlideLeft","SlideRight","Zoom","Pop","Bounce",
    "Shake","Lift","Press","Pulse","Float","Wipe","Underline","Grow"
};
constexpr std::string_view faces[]={"Normal","Bold","Display","Serif","Mono"};
constexpr std::string_view icons[]={"Play","Folder","Sliders","Bell","Cube","Left","Right",
    "Arrow","Check","Down","Plus","Star","Coffee","Chip","Puzzle","Grid","Settings"};
enum class Token { Word, Integer, Color, String, Symbol, Eof };
bool alpha(char c) {
    return (c>='A' && c<='Z') || (c>='a' && c<='z') || c=='_';
}
bool digit(char c) { return c>='0' && c<='9'; }
class Parser {
    std::string_view input;
    int line=1,col=1,row=1,column=1;
    Token kind{};
    std::string token;
    Program p;
    std::set<std::string> names;
    std::map<std::string,std::uint32_t> colors;
    std::map<std::string,Index> maximum;
    [[noreturn]] void fail(std::string why) const {
        throw std::invalid_argument("Fast "+std::to_string(row)+":"+std::to_string(column)+": "+why);
    }
    char peek() const { return input.empty() ? 0 : input.front(); }
    char take() {
        auto c=peek();
        if (input.empty()) fail("unexpected end of source");
        input.remove_prefix(1);
        if (c=='\n') { ++line; col=1; } else ++col;
        return c;
    }
    void next() {
        for (;;) {
            while (peek()==' ' || peek()=='\n' || peek()=='\r' || peek()=='\t') take();
            if (!input.starts_with("//")) break;
            while (!input.empty() && peek()!='\n') take();
        }
        row=line; column=col;
        token.clear();
        if (input.empty()) { kind=Token::Eof; return; }
        if (peek()=='"') {
            kind=Token::String;
            take();
            while (peek()!='"') {
                auto c=take();
                if (c=='\\') {
                    c=take();
                    if (c!='"' && c!='\\') fail("unsupported escape");
                }
                token+=c;
                if (token.size()>1024) fail("string exceeds 1024 bytes");
            }
            take();
            auto rest=std::string_view(token);
            while (!rest.empty()) {
                bool valid=true;
                auto cp=detail::nextScalar(rest,&valid);
                if (!valid || !detail::singleLineScalar(cp)) fail("expected single-line UTF-8");
            }
        } else if (alpha(peek())) {
            kind=Token::Word;
            do token+=take(); while (alpha(peek()) || digit(peek()));
            if (token.size()>64) fail("identifier too long");
        } else if (digit(peek())) {
            kind=Token::Integer;
            while (digit(peek())) token+=take();
        } else if (peek()=='#') {
            kind=Token::Color;
            take();
            for (int i=0;i<6;++i) token+=take();
        } else {
            kind=Token::Symbol;
            token+=take();
            if (token=="=" && (peek()=='=' || peek()=='>')) token+=take();
        }
    }
    bool accept(std::string_view s) {
        if ((kind!=Token::Symbol && kind!=Token::Word) || token!=s) return false;
        next(); return true;
    }
    void want(std::string_view s) {
        if (!accept(s)) fail("expected '"+std::string(s)+"'");
    }
    std::string word() {
        if (kind!=Token::Word) fail("expected identifier");
        auto s=token; next(); return s;
    }
    std::string declare() {
        if (kind!=Token::Word || !names.insert(token).second) fail("invalid or duplicate name '"+token+"'");
        return word();
    }
    std::string literal() {
        if (kind!=Token::String) fail("expected string literal");
        auto s=token; next(); return s;
    }
    int number(int lo=0,int hi=16384) {
        int n=0;
        if (kind!=Token::Integer || std::from_chars(token.data(),token.data()+token.size(),n).ec!=std::errc{}
            || n<lo || n>hi) fail("expected integer "+std::to_string(lo)+".."+std::to_string(hi));
        next(); return n;
    }
    std::uint32_t color() {
        if (kind==Token::Word && colors.contains(token)) return colors.at(word());
        if (kind!=Token::Color) fail("expected #RRGGBB or named color");
        std::uint32_t value;
        auto end=token.data()+token.size();
        auto [ptr,ec]=std::from_chars(token.data(),end,value,16);
        if (ec!=std::errc{} || ptr!=end) fail("invalid RGB color");
        next(); return value;
    }
    template<class E, std::size_t N>
    E symbol(const std::string_view (&items)[N]) {
        auto pos=std::ranges::find(items,token);
        if (kind!=Token::Word || pos==std::end(items)) fail("unknown name '"+token+"'");
        next();
        return E(pos-items);
    }
    ct_rect rectangle() {
        float x=number(); want(","); float y=number(); want(",");
        float w=number(1); want(","); float h=number(1);
        return {x,y,w,h};
    }
    std::string state() {
        if (!p.initial.contains(token)) fail("expected declared int state");
        return word();
    }
    Binding binding(bool field=false) {
        if (kind==Token::String) return {literal(),{},{}};
        if (field && p.strings.contains(token)) return {{},{},word()};
        if (!p.tables.contains(token)) fail("expected string or string[] lookup");
        auto table=word(); want("["); auto key=state(); want("]");
        return {{},table,key};
    }
    Condition condition() {
        auto key=state(); want("=="); return {key,number()};
    }
    Transition animation() {
        auto effect=symbol<Motion>(motions);
        want("(");
        int ms=number(1,60000),delay=0;
        if (accept(",")) delay=number(0,60000);
        want(")");
        return {effect,ms,delay};
    }
    void style(Widget& w) {
        std::set<std::string> seen;
        while (!accept("}")) {
            if (!seen.insert(token).second) fail("duplicate property '"+token+"'");
            auto name=word(); want("=");
            if (name=="Text") w.text=binding(true);
            else if (name=="Detail" && w.kind==Kind::Card) w.detail=binding();
            else if (name=="Note" && w.kind==Kind::Card) w.note=binding();
            else if (name=="Image" && (w.kind==Kind::Image || w.kind==Kind::Card || w.kind==Kind::Avatar))
                w.image=binding();
            else if (name=="Icon") w.icon=icons[symbol<unsigned>(icons)];
            else if (name=="Ink") w.ink=color();
            else if (name=="Paper") w.paper=color();
            else if (name=="Accent") w.accent=color();
            else if (name=="Size") w.size=number(1,256);
            else if (name=="Radius") w.radius=number(0,512);
            else if (name=="Value" && w.kind==Kind::Progress) w.value=number(0,100);
            else if (name=="Center") {
                w.center=accept("true");
                if (!w.center) want("false");
            }
            else if (name=="Face") w.face=symbol<Face>(faces);
            else if (name=="Visible") w.visible=condition();
            else if (name=="Selected" && w.button()) w.selected=condition();
            else if (name=="Enter") w.enter=animation();
            else if (name=="Hover" && w.button()) w.hover=animation();
            else fail("unsupported property '"+name+"'");
            if (!accept(",")) { want("}"); break; }
        }
    }
    void wire() {
        Wire w;
        w.line=row; w.column=column;
        w.source=word(); want("."); want("Click"); want("=>"); w.target=word();
        if (accept(".")) {
            if (token!="Set" && token!="Next" && token!="Previous") fail("expected Set, Next or Previous");
            w.action=word(); want("("); w.value=number(w.action=="Set" ? 0 : 1); want(")");
        }
        p.wires.push_back(w);
    }
    void declaration() {
        if (accept("wire")) { wire(); return; }
        if (accept("Background")) { want("="); p.background=color(); return; }
        if (accept("event")) { p.events.push_back(declare()); return; }
        if (accept("int")) {
            auto id=declare(); want("="); maximum[id]=p.initial[id]=number(); return;
        }
        if (accept("color")) {
            auto id=declare(); want("="); colors[id]=color(); return;
        }
        if (accept("string")) {
            if (!accept("[")) {
                auto id=declare(); want("="); p.strings[id]=literal(); return;
            }
            want("]"); auto id=declare(); want("="); want("[");
            auto& table=p.tables[id];
            do table.push_back(literal()); while (accept(","));
            want("]"); return;
        }
        if (accept("sprite")) {
            auto id=declare(); want("="); want("new"); want("(");
            auto asset=literal(); want(","); p.sprites[id]={asset,rectangle()}; want(")");
            return;
        }
        Widget w{};
        w.line=row; w.column=column;
        w.kind=symbol<Kind>(types);
        w.key=declare();
        w.paper=p.background;
        want("="); want("new"); want("(");
        w.bounds=rectangle(); want(")");
        if (w.bounds.x+w.bounds.w>p.width || w.bounds.y+w.bounds.h>p.height)
            fail("bounds exceed design surface");
        if (accept("{")) style(w);
        if (w.hover.motion!=Motion::None && w.hover.motion!=Motion::Lift && w.hover.motion!=Motion::Press &&
            w.hover.motion!=Motion::Underline && w.hover.motion!=Motion::Grow && w.hover.motion!=Motion::Shake &&
            w.hover.motion!=Motion::Pulse && w.hover.motion!=Motion::Float && w.hover.motion!=Motion::Bounce)
            fail("Hover needs a reversible motion");
        if (w.enter.motion==Motion::Lift || w.enter.motion==Motion::Press || w.enter.motion==Motion::Grow ||
            w.enter.motion==Motion::Underline) fail("use this motion with Hover");
        if (w.enter.motion==Motion::Wipe && w.kind!=Kind::Rule && w.kind!=Kind::Panel && w.kind!=Kind::Progress)
            fail("Wipe requires Rule, Panel or Progress");
        if (w.hover.motion==Motion::Underline && w.kind!=Kind::Tab) fail("Underline requires Tab");
        if (w.button() && w.text.literal.empty() && w.text.state.empty()) fail("interactive widget needs Text");
        p.widgets.push_back(std::move(w));
    }
    void check() {
        std::set<std::pair<std::string,std::string>> edges;
        for (const auto& w:p.wires) {
            row=w.line; column=w.column;
            auto src=std::ranges::find(p.widgets,w.source,&Widget::key);
            if (src==p.widgets.end() || !src->button()) fail("no Click output on '"+w.source+"'");
            if (!edges.emplace(w.source,w.target).second) fail("duplicate wire");
            if (w.action.empty()) {
                if (std::ranges::find(p.events,w.target)==p.events.end()) fail("expected event target '"+w.target+"'");
            } else {
                if (!p.initial.contains(w.target)) fail("expected int target '"+w.target+"'");
                auto& max=maximum[w.target];
                max=std::max(max,w.action=="Set" ? w.value : w.value-1);
            }
        }
        for (const auto& w:p.widgets) {
            row=w.line; column=w.column;
            for (auto b:{&w.text,&w.detail,&w.note,&w.image}) {
                if (!b->table.empty() && std::size_t(maximum.at(b->state))>=p.tables.at(b->table).size())
                    fail(w.key+": possible index outside '"+b->table+"'");
            }
            auto image=[&](const std::string& key) {
                if (!key.empty() && !p.sprites.contains(key)) fail(w.key+": unknown sprite '"+key+"'");
            };
            if (w.image.table.empty()) image(w.image.literal);
            else for (auto& key:p.tables.at(w.image.table)) image(key);
        }
    }
public:
    Program run(std::string_view source) {
        if (source.size()>1024*1024) fail("source exceeds 1 MiB");
        input=source;
        if (input.starts_with("\xef\xbb\xbf")) input.remove_prefix(3);
        next();
        if (accept("using")) { want("Tessel"); want("."); want("Fast"); want(";"); }
        want("view"); p.name=word(); want("("); p.width=number(1); want(",");
        p.height=number(1); want(")"); want("{");
        while (!accept("}")) {
            if (names.size()+p.wires.size()>=2048) fail("too many declarations");
            declaration(); want(";");
        }
        if (kind!=Token::Eof) fail("unexpected trailing input");
        if (p.widgets.empty()) fail("empty view");
        check();
        return std::move(p);
    }
};
}
Program parse(std::string_view source) { return Parser{}.run(source); }
}
