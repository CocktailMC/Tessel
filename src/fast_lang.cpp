#include "fast_internal.hpp"
#include "utf8.hpp"

#include <algorithm>
#include <charconv>
#include <set>

namespace tessel::fast::internal {
bool Widget::button() const {
    using enum Kind;
    return kind==Button || kind==Primary || kind==Tab || kind==IconButton ||
           kind==Disclosure || kind==MenuItem || kind==Chip || kind==Choice || kind==Card || kind==Switch || kind==Avatar || kind==Link;
}

namespace {
constexpr std::string_view types[]={
    "Text","Rule","Panel","Image","Button","Tab","IconButton","Primary","Choice",
    "Card","Status","Badge","Avatar","Progress","Switch","Ruler","Marker","Link",
    "SearchBox","Disclosure","MenuItem","Chip","Toast","Spinner","Skeleton","ListView"
};
constexpr std::string_view motions[]={
    "None","Fade","Rise","Drop","SlideLeft","SlideRight","Zoom","Pop","Bounce",
    "Shake","Lift","Press","Pulse","Float","Wipe","Underline","Grow","Spring","ZoomOut","Glide","Crossfade","Smooth"
};
constexpr std::string_view roles[]={"Background","Ink","Surface","Muted","Accent","OnAccent","Border","Focus","Success"};
constexpr std::string_view anchors[]={"Center","Left","Right","Stretch"};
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
            if ((token=="!" && peek()=='=') || (token=="&" && peek()=='&')) token+=take();
            else if (token=="=" && (peek()=='=' || peek()=='>')) token+=take();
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
    Index integer(Index lo,Index hi) {
        Index n=0;
        if (kind!=Token::Integer || std::from_chars(token.data(),token.data()+token.size(),n).ec!=std::errc{}
            || n<lo || n>hi) fail("expected integer "+std::to_string(lo)+".."+std::to_string(hi));
        next(); return n;
    }
    int number(int lo=0,int hi=16384) { return int(integer(lo,hi)); }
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
        if (!p.initial.contains(token) && (p.navigator.empty() || token!=p.navigator)) fail("expected declared int state");
        return word();
    }
    bool source(const std::string& key) const {
        return std::ranges::find(p.sources,key)!=p.sources.end();
    }
    bool list(const std::string& key) const {
        auto it=std::ranges::find(p.widgets,key,&Widget::key);
        return it!=p.widgets.end() && it->kind==Kind::ListView;
    }
    Binding binding(bool field=false) {
        if (kind==Token::String) return {literal(),{},{}};
        if (field && (source(token) || list(token))) {
            auto key=word(); want(".");
            if (token!="Count" && !(token=="Selected" && list(key))) fail("expected Count or list Selected");
            return {{},{},key+"."+word()};
        }
        if (field && !p.inbox.empty() && token==p.inbox) {
            auto key=word(); want(".");
            if (accept("Message")) return {{},{},key+".Message"};
            if (accept("Unread")) return {{},{},key+".Unread"};
            want("Item"); want("("); int i=number(0,p.capacity-1); want(")");
            return {{},{},key+".Item"+std::to_string(i)};
        }
        if (field && (p.strings.contains(token) || p.progress.contains(token))) return {{},{},word()};
        if (!p.tables.contains(token)) fail("expected string or string[] lookup");
        auto table=word(); want("["); auto key=state(); want("]");
        return {{},table,key};
    }
    Index themeName() {
        auto it=std::ranges::find(p.themes,token,&Palette::name);
        if (it==p.themes.end()) fail("unknown theme '"+token+"'");
        word();
        return it-p.themes.begin();
    }
    Index pageName() {
        auto it=std::ranges::find(p.pages,token);
        if (it==p.pages.end()) fail("unknown page '"+token+"'");
        word();
        return it-p.pages.begin();
    }
    Condition condition() {
        if (source(token) || list(token)) {
            auto key=word(); want(".");
            if (accept("Count")) {
                // Compare the existing numeric slot. A keyed model can contain
                // one row for every distinct 32-bit key, including zero.
                bool negate=accept("!=");
                if (!negate) want("==");
                return {key+".Count",integer(0,Index{1}<<32),negate};
            }
            bool valid=source(key) ?
                token=="Loading" || token=="Ready" || token=="Failed" || token=="Cancelled" ||
                token=="Bound" || token=="Unbound" || token=="Idle" :
                token=="HasSelection" || token=="NoSelection" || token=="Empty" || token=="HasItems";
            if (!valid) fail("expected source or list predicate");
            return {key+"."+word(),1};
        }
        if (!p.inbox.empty() && token==p.inbox) {
            auto key=word(); want(".");
            if (accept("Has")) {
                want("("); int i=number(0,p.capacity-1); want(")");
                return {key+".Has"+std::to_string(i),1};
            }
            if (token!="Showing" && token!="Empty" && token!="HasUnread") fail("expected notification predicate");
            return {key+"."+word(),1};
        }
        bool percent=p.progress.contains(token);
        auto key=percent ? word() : state();
        if (key==p.navigator && accept(".")) {
            if (token!="CanBack" && token!="CanForward") fail("expected navigation predicate");
            return {key+"."+word(),1};
        }
        bool negate=accept("!=");
        if (!negate) want("==");
        if (key==p.navigator) return {key,kind==Token::Word ? pageName() : number(0,int(p.pages.size())-1),negate};
        auto n=key=="Theme" && !p.themes.empty() && kind==Token::Word ? themeName() : number(0,percent ? 100 : 16384);
        return {key,n,negate};
    }
    void paint(Tone& role,std::uint32_t& value) {
        if (!p.themes.empty() && accept("Theme")) {
            want("."); role=symbol<Tone>(roles);
        } else {
            role=Tone::Fixed;
            value=color();
        }
    }
    void theme() {
        if (p.themes.empty()) {
            if (!names.insert("Theme").second) fail("Theme is already declared");
            p.initial["Theme"]=0;
        }
        Palette palette;
        palette.name=declare();
        std::set<Tone> seen;
        want("{");
        while (!accept("}")) {
            auto role=symbol<Tone>(roles);
            if (!seen.insert(role).second) fail("duplicate theme color");
            want("=");
            palette.rgb.at(std::size_t(role))=color();
            if (!accept(",")) { want("}"); break; }
        }
        maximum["Theme"]=Index(p.themes.size());
        p.themes.push_back(palette);
    }
    void layout() {
        Layout l{};
        l.name=declare();
        want("("); l.maxWidth=number(1); want(","); l.width=number(1); want(","); l.height=number(1);
        if (accept(",")) {
            if (accept("Portrait")) l.portrait=true;
            else if (accept("OrHeight")) {
                want("("); l.orHeight=number(1); want(")");
            } else {
                want("Inherit");
                if (l.width!=p.width || l.height!=p.height) fail("Inherit requires the original view dimensions");
                l.inherit=true;
            }
        }
        want(")"); want("{");
        for (auto& other:p.layouts)
            if (other.maxWidth==l.maxWidth && other.portrait==l.portrait) fail("ambiguous breakpoint");
        std::set<std::size_t> used;
        auto place=[&](Placement& spec) {
            auto it=std::ranges::find(p.widgets,token,&Widget::key);
            if (it!=p.widgets.end() && it->layer) fail("overlay items use local coordinates");
            if (it==p.widgets.end()) fail("unknown layout item '"+token+"'");
            std::size_t index=it-p.widgets.begin();
            if (!used.insert(index).second) fail("layout item placed twice");
            spec.rows.push_back(index);
            word();
        };
        std::optional<std::size_t> guard;
        for (;;) {
            if (accept("}")) {
                if (!guard) break;
                guard.reset();
                continue;
            }
            if (accept("if")) {
                if (guard) fail("nested placement guard");
                want("(");
                auto it=std::ranges::find(p.widgets,token,&Widget::key);
                if (it==p.widgets.end()) fail("unknown visibility source");
                guard=it-p.widgets.begin();
                word(); want("."); want("Visible"); want(")"); want("{");
                continue;
            }
            Placement spec{};
            spec.guard=guard;
            bool grid=accept("grid");
            if (!grid) { place(spec); want("="); want("new"); }
            want("("); spec.bounds=rectangle();
            if (grid) {
                want(","); spec.columns=number(1,256);
                want(","); spec.gap=number();
                spec.anchor=Anchor::Stretch;
            }
            if (accept(",")) {
                if (kind==Token::Word) spec.anchor=symbol<Anchor>(anchors);
                else {
                    spec.size=number(1,256);
                    if (accept(",")) spec.anchor=symbol<Anchor>(anchors);
                }
            }
            want(")");
            if (grid) {
                want("{");
                do place(spec); while (accept(","));
                want("}");
            }
            if (spec.size) for (auto i:spec.rows)
                if (p.widgets[i].kind==Kind::SearchBox) fail("set SearchBox size on its declaration");
            auto b=spec.bounds;
            auto rows=(spec.rows.size()+spec.columns-1)/spec.columns;
            if (b.x+b.w>l.width || b.y+b.h*rows+spec.gap*(rows-1)>l.height ||
                b.w<=spec.gap*(spec.columns-1)) fail("invalid track size or layout outside canvas");
            want(";");
            l.groups.push_back(std::move(spec));
        }
        if (l.groups.empty()) fail("empty layout");
        p.layouts.push_back(std::move(l));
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
            if (w.kind==Kind::ListView && name!="Items" && name!="Search" && name!="RowHeight" &&
                name!="Visible" && name!="Ink" && name!="Paper" && name!="Accent" &&
                name!="Size" && name!="Face" && name!="Radius") fail("unsupported ListView property '"+name+"'");
            if (name=="Items" && w.kind==Kind::ListView) {
                if (!source(token)) fail("Items requires a declared source");
                w.items=word();
            } else if (name=="RowHeight" && w.kind==Kind::ListView) w.rowHeight=number(16,512);
            else if (name=="Search" && w.kind==Kind::ListView) w.search=word();
            else if (name=="RequiresSelection" && w.button()) {
                if (!list(token)) fail("RequiresSelection requires a declared ListView");
                w.requiresSelection=word();
            }
            else if (name=="Text") w.text=binding(true);
            else if (name=="Detail" && w.kind==Kind::Card) w.detail=binding();
            else if (name=="Note" && w.kind==Kind::Card) w.note=binding();
            else if (name=="Image" && (w.kind==Kind::Image || w.kind==Kind::Card || w.kind==Kind::Avatar))
                w.image=binding();
            else if (name=="Icon") w.icon=icons[symbol<unsigned>(icons)];
            else if (name=="Ink") paint(w.foreground,w.ink);
            else if (name=="Paper") paint(w.background,w.paper);
            else if (name=="Accent") paint(w.highlight,w.accent);
            else if (name=="Size") w.size=number(1,256);
            else if (name=="Radius") w.radius=number(0,512);
            else if (name=="Value" && w.kind==Kind::Progress) {
                if (kind==Token::Word && p.progress.contains(token)) w.progress=word();
                else w.value=number(0,100);
            }
            else if (name=="Filter") w.filter=word();
            else if (name=="EmptyFor") w.emptyFor=word();
            else if (name=="Change") {
                w.change=animation();
                if (!(w.kind==Kind::Image && w.change.motion==Motion::Crossfade) &&
                    !(w.kind==Kind::Progress && w.change.motion==Motion::Smooth))
                    fail("Change requires Image/Crossfade or Progress/Smooth");
            }
            else if (name=="Center") {
                w.center=accept("true");
                if (!w.center) want("false");
            }
            else if (name=="Face") w.face=symbol<Face>(faces);
            else if (name=="Visible") {
                do {
                    if (w.visible.size()>=8) fail("too many visibility conditions");
                    w.visible.push_back(condition());
                } while (accept("&&"));
            }
            else if (name=="Selected" && w.button()) w.selected=condition();
            else if (name=="Enter") w.enter=animation();
            else if (name=="Hover" && w.button()) w.hover=animation();
            else fail("unsupported property '"+name+"'");
            if (!accept(",")) { want("}"); break; }
        }
    }
    void resetWire(std::string id,std::string member,bool tuple) {
        std::vector<std::string> inputs;
        for (;;) {
            if (inputs.size()==ResetKey{}.size()) fail("too many reset inputs");
            if (member.empty()) {
                if (!p.initial.contains(id) && !p.progress.contains(id)) fail("expected int or percent reset input");
            } else {
                if (!(member=="Key" && list(id)) && !(member=="Bound" && source(id)))
                    fail("expected ListView.Key or source.Bound");
                id+="."+member;
            }
            if (std::ranges::find(inputs,id)!=inputs.end()) fail("duplicate reset input");
            inputs.push_back(id);
            if (!tuple || !accept(",")) break;
            id=word();
            member=accept(".") ? word() : std::string{};
        }
        if (tuple) want(")");
        want("=>"); auto target=word(); want("."); want("Reset");
        if (!p.initial.contains(target) || (target=="Theme" && !p.themes.empty()))
            fail("Reset requires a declared int target");
        if (p.resets.contains(target)) fail("duplicate Reset binding");
        // Reject feedback at the wire that closes the cycle, before a host
        // starts adding its own graph nodes. Event actions are independent.
        auto pending=inputs;
        std::set<std::string> seen;
        while (!pending.empty()) {
            auto key=std::move(pending.back());
            pending.pop_back();
            if (key==target) fail("Reset cycle at '"+target+"'");
            if (!seen.insert(key).second) continue;
            auto it=p.resets.find(key);
            if (it!=p.resets.end()) pending.insert(pending.end(),it->second.begin(),it->second.end());
        }
        p.resets.emplace(target,std::move(inputs));
    }
    Binding notification() {
        Binding text;
        if (kind==Token::String) {
            text.literal=literal();
            if (!accept("+")) {
                if (text.literal.empty()) fail("empty notification");
                return text;
            }
            if (text.literal.size()>noticePrefixBytes) fail("notification prefix too long");
        }
        if (kind!=Token::Word) fail("expected notification binding");
        if (list(token)) {
            text.state=word(); want("."); want("Selected");
        } else {
            if (!p.tables.contains(token)) fail("expected notification text, table lookup or ListView.Selected");
            auto lookup=binding();
            text.table=std::move(lookup.table);
            text.state=std::move(lookup.state);
        }
        return text;
    }
    void wire() {
        Wire w;
        w.line=row; w.column=column;
        bool tuple=accept("(");
        w.source=word();
        if (accept(".")) w.output=word();
        if (tuple || w.output.empty() || w.output=="Key" || w.output=="Bound")
            return resetWire(w.source,w.output,tuple);
        auto src=std::ranges::find(p.widgets,w.source,&Widget::key);
        want("=>"); w.target=word();
        if (accept(".")) {
            w.action=word(); want("(");
            auto layer=std::ranges::find(p.layers,w.target,&Layer::name);
            if (source(w.target)) {
                w.type=Wire::Target::Data;
                if (w.action!="Reload" && w.action!="Cancel") fail("expected Reload or Cancel");
            } else if (layer!=p.layers.end()) {
                w.type=Wire::Target::Layer;
                w.value=layer-p.layers.begin()+1;
                if (w.action!="Open" && w.action!="Close" && w.action!="CloseAll") fail("expected Open, Close or CloseAll");
                if (src==p.widgets.end()) fail("declare the trigger before its wire");
                if (w.action!="Open" && src->layer!=std::size_t(w.value)) fail("only the owning layer can close itself");
                if (w.action=="Open" && layer->anchor && p.widgets[*layer->anchor].key!=w.source)
                    fail("menu must open from its anchor");
            } else if (w.target==p.navigator) {
                w.type=Wire::Target::Navigation;
                if (w.action=="Go" || w.action=="Replace" || w.action=="Reset") w.value=pageName();
                else if (w.action!="Back" && w.action!="Forward") fail("unknown navigation operation");
            } else if (w.target==p.inbox) {
                w.type=Wire::Target::Notices;
                if (w.action=="Post") w.message=notification();
                else if (w.action!="ReadAll" && w.action!="Dismiss" && w.action!="Clear")
                    fail("unknown notification operation");
            } else {
                if (w.action!="Set" && w.action!="Next" && w.action!="Previous") fail("expected Set, Next or Previous");
                if (w.target=="Theme" && !p.themes.empty()) {
                    w.value=w.action=="Set" ? themeName() : Index(p.themes.size());
                } else w.value=number(w.action=="Set" ? 0 : 1);
            }
            want(")");
        }
        p.wires.push_back(w);
    }
    void overlay(bool menu) {
        Layer layer{declare(),{},p.widgets.size(),0};
        want("(");
        auto label=literal();
        if (label.empty()) fail("overlay needs an accessible name");
        want(",");
        if (menu) {
            auto it=std::ranges::find(p.widgets,token,&Widget::key);
            if (it==p.widgets.end() || !it->button()) fail("expected menu anchor button");
            layer.anchor=it-p.widgets.begin();
            word(); want(",");
        }
        int width=number(1); want(","); int height=number(1); want(")");
        Widget panel{};
        panel.kind=Kind::Panel;
        panel.key=layer.name;
        panel.text.literal=label;
        panel.layer=p.layers.size()+1;
        panel.bounds={0,0,float(width),float(height)};
        panel.background=Tone::Surface;
        panel.radius=10;
        p.widgets.push_back(std::move(panel));
        want("{");
        bool focusable=false;
        while (!accept("}")) {
            if (names.size()+p.wires.size()+p.resets.size()>=2048) fail("too many declarations");
            control(p.layers.size()+1,width,height); want(";");
            auto& w=p.widgets.back();
            focusable|=w.button() || w.kind==Kind::SearchBox;
        }
        if (!focusable) fail("overlay needs a focusable control");
        layer.end=p.widgets.size();
        p.layers.push_back(std::move(layer));
    }
    void declaration() {
        if (accept("source")) { p.sources.push_back(declare()); return; }
        if (accept("navigator")) {
            if (!p.navigator.empty()) fail("duplicate navigator");
            p.navigator=declare(); want("="); want("[");
            do p.pages.push_back(declare()); while (accept(","));
            want("]");
            maximum[p.navigator]=Index(p.pages.size()-1);
            return;
        }
        if (accept("notifications")) {
            if (!p.inbox.empty()) fail("duplicate notification center");
            p.inbox=declare(); want("("); p.capacity=number(1,32); want(",");
            p.timeout=number(0,60000); want(")");
            return;
        }
        if (accept("menu")) { overlay(true); return; }
        if (accept("dialog")) { overlay(false); return; }
        if (accept("theme")) {
            if (!p.widgets.empty() || !p.wires.empty() || !p.resets.empty()) fail("declare themes before controls and wires");
            theme(); return;
        }
        if (accept("layout")) { layout(); return; }
        if (accept("percent")) {
            auto id=declare(); want("="); p.progress[id]=number(0,100); return;
        }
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
            auto asset=literal(); want(",");
            auto& sprite=p.sprites[id];
            sprite={asset,rectangle()};
            if (accept(",")) {
                sprite.key=color();
                want(","); sprite.tolerance=number(0,64);
            }
            want(")");
            return;
        }
        control(0,p.width,p.height);
    }
    void control(std::size_t layer,int width,int height) {
        Widget w{};
        w.layer=layer;
        w.line=row; w.column=column;
        w.kind=symbol<Kind>(types);
        w.key=declare();
        w.paper=p.background;
        if (w.kind==Kind::SearchBox || w.kind==Kind::ListView) w.size=16;
        if (w.kind==Kind::Chip || w.kind==Kind::MenuItem || w.kind==Kind::Toast ||
            w.kind==Kind::SearchBox || w.kind==Kind::ListView || w.kind==Kind::Skeleton) w.background=Tone::Surface;
        want("="); want("new"); want("(");
        w.bounds=rectangle(); want(")");
        if (w.bounds.x+w.bounds.w>width || w.bounds.y+w.bounds.h>height)
            fail("bounds exceed design surface");
        if (accept("{")) style(w);
        if (!w.requiresSelection.empty())
            w.visible.push_back({w.requiresSelection+".HasSelection",1});
        if (w.kind==Kind::ListView && w.items.empty()) fail("ListView requires Items");
        if (w.kind==Kind::SearchBox && (w.text.literal.empty() || w.enter.duration))
            fail("SearchBox requires a fixed accessible label and no entrance transform");
        if (w.enter.motion==Motion::Crossfade || w.enter.motion==Motion::Smooth)
            fail("use this motion with Change");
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
        std::ranges::sort(p.layouts,[](const Layout& a,const Layout& b) {
            return a.maxWidth==b.maxWidth ? a.portrait>b.portrait : a.maxWidth<b.maxWidth;
        });
        std::set<std::pair<std::string,std::string>> edges;
        std::set<std::string> transitions;
        for (const auto& w:p.wires) {
            row=w.line; column=w.column;
            auto src=std::ranges::find(p.widgets,w.source,&Widget::key);
            if (src==p.widgets.end() || (!src->button() && src->kind!=Kind::SearchBox && src->kind!=Kind::ListView)) fail("no Click output on '"+w.source+"'");
            auto expected=src->kind==Kind::ListView ? "Activate" : src->kind==Kind::SearchBox ? "Submit" : "Click";
            if (w.output!=expected) fail("expected "+w.source+"."+expected);
            if (!w.message.state.empty() && w.message.table.empty() &&
                w.source!=w.message.state && src->requiresSelection!=w.message.state)
                fail("Post requires activation of the same list or a matching RequiresSelection button");
            if (!edges.emplace(w.source,w.target).second) fail("duplicate wire");
            if (w.type!=Wire::Target::Ordinary) {
                if ((w.type==Wire::Target::Navigation || w.type==Wire::Target::Layer) && !transitions.insert(w.source).second)
                    fail("only one navigation or layer transition per trigger");
                continue;
            }
            if (w.action.empty()) {
                if (std::ranges::find(p.events,w.target)==p.events.end()) fail("expected event target '"+w.target+"'");
            } else {
                if (!p.initial.contains(w.target)) fail("expected int target '"+w.target+"'");
                auto& max=maximum[w.target];
                max=std::max(max,w.action=="Set" ? w.value : w.value-1);
            }
        }
        // Later Set/Next wires can extend the range of a notification lookup.
        for (const auto& w:p.wires) {
            if (w.message.table.empty()) continue;
            row=w.line; column=w.column;
            if (std::size_t(maximum.at(w.message.state))>=p.tables.at(w.message.table).size())
                fail("Post: possible index outside '"+w.message.table+"'");
        }
        for (const auto& w:p.widgets) {
            row=w.line; column=w.column;
            if (!w.search.empty()) {
                auto box=std::ranges::find(p.widgets,w.search,&Widget::key);
                if (box==p.widgets.end() || box->kind!=Kind::SearchBox || box->layer!=w.layer)
                    fail("Search requires a SearchBox in the same layer");
            }
            if (!w.filter.empty() || !w.emptyFor.empty()) {
                if (!w.filter.empty() && !w.emptyFor.empty()) fail("Filter conflicts with EmptyFor");
                if (!w.filter.empty() && (w.text.literal.empty() || !w.detail.table.empty()))
                    fail("Filter requires a literal caption and detail");
                auto& target=w.filter.empty() ? w.emptyFor : w.filter;
                if (!w.emptyFor.empty() && std::ranges::find(p.widgets,target,&Widget::filter)==p.widgets.end())
                    fail("EmptyFor requires at least one filtered widget");
                auto src=std::ranges::find(p.widgets,target,&Widget::key);
                if (src==p.widgets.end() || src->kind!=Kind::SearchBox || w.kind==Kind::SearchBox)
                    fail("expected a SearchBox");
            }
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
            if (names.size()+p.wires.size()+p.resets.size()>=2048) fail("too many declarations");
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
