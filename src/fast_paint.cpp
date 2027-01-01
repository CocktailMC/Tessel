#include "fast_internal.hpp"
#include "editor.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace tessel::fast {
namespace {
using namespace internal;
using Color=std::uint32_t;
Color mix(Color a,Color b,float t) {
    Color out=0;
    for (int shift:{0,8,16}) {
        auto v=std::lerp(float(a>>shift&255),float(b>>shift&255),std::clamp(t,0.f,1.f));
        out|=Color(std::round(v))<<shift;
    }
    return out;
}

// Widgets draw in design coordinates. Only their paint transforms move during
// a transition. Input, focus, accessibility and layout retain a stable target.
struct FieldBrush final : Painter {
    Picture& pic;
    explicit FieldBrush(Picture& pic):pic(pic) {}
    void rounded(ct_rect b,Color color,float r) override {
        pic.commands.push_back({Command::Kind::Box,b,color,r});
    }
    void text(ct_rect b,const std::string& s,int px,Color color,bool) override {
        if (!s.empty()) pic.commands.push_back({Command::Kind::Text,b,color,0,s,px,Face::Field});
    }
};

// Elide only the paint command. Search, clipboard and accessibility keep the
// exact source string. Passing the final box accounts for padding and icons.
void line(Picture& pic,ct_rect b,const std::string& label,int px,Color c,Face face,
          const Measure& measure,bool center=false) {
    auto fitted=detail::fitLine(label,b.w,px,measure);
    if (!fitted.empty())
        pic.commands.push_back({Command::Kind::Text,b,c,0,std::move(fitted),px,face,center});
}

struct Brush {
    Picture& pic;
    const Palette& theme;
    const Widget& w;
    const Item& item;
    float unit;
    ct_rect rect(float x,float y,float width,float height) const {
        auto b=item.bounds;
        auto k=unit*item.pose.scale;
        return {b.x+b.w*.5f+(x-w.bounds.w*.5f)*k+item.pose.x*unit,
                b.y+b.h*.5f+(y-w.bounds.h*.5f)*k+item.pose.y*unit,width*k,height*k};
    }
    void box(float x,float y,float width,float height,Color c,float r=0) {
        if (width<=0 || height<=0) return;
        pic.commands.push_back({Command::Kind::Box,rect(x,y,width,height),c,r*unit});
    }
    void border(float x,float y,float width,float height,Color color,float d) {
        box(x,y,width,d,color); box(x,y+height-d,width,d,color);
        box(x,y,d,height,color); box(x+width-d,y,d,height,color);
    }
    void text(float x,float y,float width,float height,const std::string& label,float size,
              Color c, Face face, bool center=false, bool fit=false) {
        if (label.empty() || width<=0 || height<=0) return;
        int px=std::clamp(int(std::round(unit*size*item.pose.scale)),1,512);
        auto b=rect(x,y,width,height);
        if (fit) line(pic,b,label,px,c,face,*item.measure,center);
        else pic.commands.push_back({Command::Kind::Text,b,c,0,label,px,face,center});
    }
    void caption(float x,float y,float width,float height,float size,Color c,Face face,bool center=false) {
        const auto& state=w.text.state;
        bool fit=state.ends_with(".Selected") || state.ends_with(".Message") || state.find(".Item")!=std::string::npos;
        text(x,y,width,height,item.text,size,c,face,center,fit);
    }
    void image(float x,float y,float width,float height) {
        if (width<=0 || height<=0 || item.image.atlas.empty()) return;
        Command cmd{Command::Kind::Image,rect(x,y,width,height),w.accent};
        cmd.sprite=item.image;
        pic.commands.push_back(std::move(cmd));
    }
    // A bounded set of short strokes is shared by the SVG and native backends.
    void icon(std::string_view name,float x,float y,float size,Color c) {
        if (name.empty() || size<=0) return;
        const auto u=size/24;
        auto line=[&](float a,float b,float d,float e,float thickness=1.7f) {
            auto dx=d-a,dy=e-b;
            int n=dx && dy ? int(std::ceil(std::max(std::abs(dx),std::abs(dy))*1.5f)) : 0;
            float r=thickness/2;
            if (!n) box(x+u*(std::min(a,d)-r),y+u*(std::min(b,e)-r),u*(std::abs(dx)+thickness),
                        u*(std::abs(dy)+thickness),c,u*r);
            else for (int i=0;i<=n;++i)
                box(x+u*(a+dx*i/n-r),y+u*(b+dy*i/n-r),2*u*r,2*u*r,c,u*r);
        };
        auto path=[&](std::initializer_list<float> xy) {
            for (auto a=xy.begin();a+1<xy.end()-2;a+=2) line(a[0],a[1],a[2],a[3]);
        };
        if (name=="Left" || name=="Right") {
            line(3,12,21,12);
            if (name=="Left") path({10,5,3,12,10,19});
            else path({14,5,21,12,14,19});
        } else if (name=="Arrow") path({5,19,19,5,6,5,19,5,19,18});
        else if (name=="Plus" || name=="Star") {
            auto d=name=="Star" ? 4.f : 1.7f;
            line(12,2,12,22,d); line(2,12,22,12,d);
            if (d>2) { line(5,5,19,19,d); line(19,5,5,19,d); }
        } else if (name=="Check") path({3,12,9,18,21,6});
        else if (name=="Down") path({5,9,12,16,19,9});
        else if (name=="Folder") path({2,20,2,5,9,5,11,7,22,7,22,20,2,20,2,10,22,10});
        else if (name=="Play") {
            for (int i=0;i<24;++i) box(x+(5+i*.65f)*u,y+(3+i*.375f)*u,u*.8f,(18-i*.75f)*u,c);
        } else if (name=="Cube") {
            path({2,7,12,2,22,7,22,17,12,22,2,17,2,7,12,12,22,7}); line(12,12,12,22);
        } else if (name=="Sliders" || name=="Settings") {
            for (int i=0;i<3;++i) {
                int k=i==1 ? 16 : 8,h=6+i*6;
                line(2,h,k-2,h); line(k+2,h,22,h);
                border(x+(k-2)*u,y+(h-2)*u,4*u,4*u,c,u*1.5f);
            }
        } else if (name=="Bell") {
            path({10,4,7,5,5,9,5,14,3,18,21,18,19,14,19,9,17,5,14,4});
            path({10,21,12,22,14,21}); line(12,2,12,4);
        } else if (name=="Coffee") {
            path({3,9,3,16,6,20,14,20,17,16,17,9,3,9,20,9,22,12,20,15,17,15});
            for (int i:{6,10,14}) line(i,3,i,5);
        } else if (name=="Chip") {
            border(x+u,y+5*u,22*u,14*u,c,u*1.5f);
            for (int i:{6,10,14,18}) line(i,9,i,14);
            for (int i:{8,16}) line(i,19,i,22);
        } else if (name=="Puzzle") {
            path({2,2,9,2,9,6,15,6,15,2,22,2,22,9,18,9,18,15,22,15,22,22,
                  15,22,15,18,9,18,9,22,2,22,2,15,6,15,6,9,2,9,2,2});
        } else if (name=="Grid") {
            for (int i:{2,14}) for (int j:{2,14}) border(x+u*i,y+u*j,8*u,8*u,c,u*1.5f);
        }
    }
    void draw() {
        const auto width=w.bounds.w, h=w.bounds.h, size=float(w.size);
        auto c=w.ink;
        auto paper=mix(w.paper,w.accent,item.hover*.18f);
        auto t=item.pressed ? .7f : item.hover;
        auto active=item.selected;
        float mark=std::min({h*.62f,width*.62f,size*1.18f});
        using enum Kind;
        switch (w.kind) {
        case ListView: throw std::logic_error("expected a list slice");
        case Rule: box(0,0,width*item.pose.reveal,h,c,w.radius); break;
        case Panel: box(0,0,width*item.pose.reveal,h,w.paper,w.radius); break;
        case Image: image(0,0,width,h); break;
        case Text: caption(0,0,width,h,size,c,w.face,w.center); break;
        case Tab: {
            caption(0,0,width,h-5,size,active ? c : mix(c,w.paper,.14f),
                 active ? Face::Bold : w.face,true);
            auto len=width*.56f*std::max(item.select,.5f*item.pose.underline);
            box((width-len)/2,h-8,len,8,w.accent);
            break;
        }
        case Primary:
            if (w.foreground==Tone::Ink) c=theme[Tone::OnAccent];
            box(0,0,width,h,mix(w.accent,c,.09f*t),w.radius);
            icon(w.icon.empty() ? "Play" : w.icon,h*.38f,(h-mark)/2,mark,c);
            caption(h*.94f,0,width-1.7f*h,h,size,c,Face::Bold);
            box(width-h*.42f,h*.4f,2,h*.15f,c);
            box(width-h*.6f,h*.55f,h*.18f,2,c);
            icon("Left",width-h*.69f,h*.44f,h*.23f,c);
            break;
        case Button: case Badge:
            box(0,0,width,h,paper,w.radius);
            caption(0,0,width,h,size,c,w.face,true);
            break;
        case IconButton: case Marker:
            if (w.kind==IconButton) {
                if (item.hover>0) box(0,0,width,h,paper,w.radius);
                if (w.radius) border(0,0,width,h,c,w.radius);
            }
            icon(w.icon,(width-mark)/2,(h-mark)/2,mark,c);
            if (w.icon=="Bell" && (w.selected.state.empty() || active)) box(width*.58f,h*.19f,h*.22f,h*.22f,w.accent,h*.11f);
            break;
        case Avatar:
            mark=std::min(h*.61f,width);
            image(0,(h-mark)/2,mark,mark);
            caption(mark+size*.78f,0,width-mark-2*size,h,size,c,Face::Bold);
            icon("Down",width-size,(h-size)/2,size,c);
            break;
        case Choice: case Disclosure: case Link: case Status: {
            float x=0;
            if (w.kind==Status) {
                box(0,(h-size*.64f)/2,size*.64f,size*.64f,w.accent);
                x=size*1.44f;
            } else if (!w.icon.empty()) {
                icon(w.icon,0,(h-mark)/2,mark,c);
                x=mark+size*.65f;
            }
            auto end=(w.kind==Choice || w.kind==Disclosure) ? size : 0.f;
            caption(x,0,width-x-end,h,size,c,w.face);
            if (end) {
                if (w.kind==Disclosure && active) box(width-size*.8f,h*.5f-1,size*.6f,2,c);
                else icon("Down",width-end,(h-end)/2,end,c);
            }
            if (w.kind==Link || w.kind==Choice) box(0,h-3,width*t,3,w.accent);
            break;
        }
        case Card: {
            box(0,0,width,h,paper);
            border(0,0,width,h,active ? c : mix(c,w.paper,.69f-.3f*t),active ? 2.7f : 1.4f);
            auto edge=h*.60f;
            image(h*.21f,(h-edge)/2,edge,edge);
            auto x=h*1.05f;
            caption(x,h*.19f,width-x-h,h*.35f,size,c,Face::Bold);
            text(x,h*.54f,width-x-h,h*.27f,item.detail,size*.73f,theme[Tone::Muted],Face::Mono);
            text(width-h*.92f,h*.30f,h*.8f,h*.4f,item.note,size*.73f,theme[Tone::Muted],Face::Normal,true);
            auto corner=h*.35f*item.select;
            for (int i=0;i<32 && corner>0;++i) {
                auto len=corner*(32-i)/32.f;
                box(width-len-2,2+i*corner/32,len,corner/32+.5f,w.accent);
            }
            if (active) icon("Check",width-h*.18f,h*.05f,h*.12f,theme.name.empty() ? c : theme[Tone::OnAccent]);
            break;
        }
        case Progress:
            box(0,0,width,h,w.paper,w.radius);
            box(0,0,width*item.progress*item.pose.reveal,h,w.accent,w.radius);
            break;
        case Switch: {
            auto track=std::min(width,h*1.8f);
            box(0,0,track,h,mix(theme.name.empty() ? 0x999999 : theme[Tone::Border],w.accent,item.select),h/2);
            box(h*.1f+(track-h)*item.select,h*.1f,h*.8f,h*.8f,theme.name.empty() ? c : theme[Tone::OnAccent],h*.4f);
            caption(track+h*.5f,0,width-track-h*.5f,h,size,c,w.face);
            break;
        }
        case SearchBox: {
            FieldBrush fields(pic);
            const auto& r=*item.row;
            std::optional<detail::FieldLayout> measured;
            const auto& layout=item.drag ? *item.drag : measured.emplace(detail::layoutField(r,*item.measure));
            // The native editor owns composition, selection and caret geometry.
            detail::paintField(fields,r,layout,{theme[Tone::Focus],theme[Tone::Border],w.paper,
                theme[Tone::Muted],mix(w.paper,theme[Tone::Focus],.34f),theme[Tone::Focus],c});
            return;
        }
        case MenuItem: case Chip: {
            auto inset=std::min(h*.3f,width*.08f);
            auto round=w.kind==Chip ? h*.5f : float(w.radius);
            box(0,0,width,h,mix(paper,w.accent,item.select),round);
            auto fg=mix(c,theme[Tone::OnAccent],item.select);
            if (w.kind==MenuItem && active) icon("Check",width-mark-inset,(h-mark)/2,mark,fg);
            caption(inset,0,width-2*inset-(w.kind==MenuItem ? mark : 0),h,size,fg,w.face,w.kind==Chip);
            break;
        }
        case Toast:
            box(0,0,width,h,w.paper,w.radius);
            box(0,0,size*.24f,h,w.accent,w.radius);
            icon("Check",size*.75f,(h-size)/2,size,w.accent);
            caption(size*2.25f,0,width-size*3,h,size,c,w.face);
            break;
        case Spinner: {
            auto radius=std::min(h,width)*.35f;
            auto d=radius*.38f;
            for (int i=0;i<10;++i) {
                auto a=(item.phase+i*.1f)*6.2831853f;
                box(width*.5f+radius*std::cos(a)-d/2,h*.5f+radius*std::sin(a)-d/2,
                    d,d,mix(w.paper,w.accent,.1f+i*.1f),d/2);
            }
            break;
        }
        case Skeleton:
            box(0,0,width,h,w.paper,w.radius);
            for (int i=0;i<32;++i) {
                auto pos=float(i)/32;
                auto light=std::max(0.f,1-std::abs(pos-(item.phase*1.6f-.3f))*3.5f);
                if (light>0) box(pos*width,0,width/32,h,mix(w.paper,w.accent,light*.42f));
            }
            break;
        case Ruler:
            for (int i=0;i<=30;++i) {
                auto len=width*(i%5==0 ? .65f : .27f);
                box(width-len,i*(h-2)/30,len,2,i%5==0 ? c : (theme.name.empty() ? 0xa1a19b : theme[Tone::Border]));
            }
            box(0,h/2-3,width,6,w.accent); box(width*.66f,h/2-3,width*.34f,6,c);
            break;
        }
        if (item.focused) border(-4,-4,width+8,h+8,theme[Tone::Focus],2);
    }
};
}

void internal::renderList(Picture& pic,const Widget& w,std::span<const RowSnapshot> rows,
                          const Palette& theme,const Measure& measure) {
    if (rows.empty()) return;
    auto box=[&](ct_rect b,Color c,float radius=0) {
        pic.commands.push_back({Command::Kind::Box,b,c,radius});
    };
    const auto pos=*rows.front().position;
    const auto rail=pos.count>Index(rows.size()) ? std::min(6.f,rows.front().bounds.w*.1f) : 0.f;
    for (const auto& row:rows) {
        auto b=row.bounds;
        auto selected=row.selected.value_or(false);
        auto background=selected ? w.accent : mix(w.paper,w.accent,row.pressed?.46f:row.hovered?.18f:0.f);
        auto ink=selected ? theme[Tone::OnAccent] : w.ink;
        b.w-=rail;
        b.h-=std::min(2.f,b.h*.1f);
        auto edge=std::min({2.f,b.h*.1f,b.w*.1f});
        if (row.focused) {
            box(b,theme[Tone::Focus],w.radius);
            b={b.x+edge,b.y+edge,b.w-edge*2,b.h-edge*2};
        }
        box(b,background,w.radius);
        float inset=std::min({16.f,b.w*.08f,b.h*.35f});
        if (selected) box({b.x+inset*.45f,b.y+b.h*.27f,inset*.18f,b.h*.46f},ink,1);
        auto size=std::clamp(int(b.h*.62f),1,w.size);
        line(pic,{b.x+inset,b.y,b.w-inset*2,b.h},row.text,size,ink,w.face,measure);
    }
    if (rail>0) {
        auto b=rows.front().bounds;
        float height=rows.back().bounds.y+rows.back().bounds.h-b.y;
        float thumb=std::min(height,std::max(16.f,height*rows.size()/pos.count));
        float top=(height-thumb)*pos.index/(pos.count-Index(rows.size()));
        box({b.x+b.w-rail*.6f,b.y,rail*.6f,height},theme[Tone::Border],2);
        box({b.x+b.w-rail*.6f,b.y+top,rail*.6f,thumb},w.ink,2);
    }
}

void internal::render(Picture& pic,const Widget& w,const Item& item,float unit,const Palette& theme) {
    auto begin=pic.commands.size();
    Brush{pic,theme,w,item,unit}.draw();
    for (auto i=begin;i<pic.commands.size();++i) pic.commands[i].opacity=item.pose.opacity;
}

static std::string escape(std::string_view text) {
    std::string result;
    for (char c:text) {
        switch (c) {
        case '&': result+="&amp;"; break;
        case '"': result+="&quot;"; break;
        case '<': result+="&lt;"; break;
        case '>': result+="&gt;"; break;
        default: result+=c;
        }
    }
    return result;
}
std::string svg(const Picture& pic,const Assets& urls) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out<<"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\""<<pic.width<<"\" height=\""<<pic.height
       <<"\" viewBox=\"0 0 "<<pic.width<<' '<<pic.height<<"\">\n";
    for (const auto& op:pic.commands) {
        auto [x,y,w,h]=op.bounds;
        auto frame=[&] {
            out<<" x=\""<<x<<"\" y=\""<<y<<"\" width=\""<<w<<"\" height=\""<<h<<"\"";
        };
        auto fill=[&] {
            out<<" fill=\"#"<<std::hex<<std::setfill('0')<<std::setw(6)<<(op.color&0xffffff)<<std::dec
               <<"\" opacity=\""<<op.opacity<<"\"";
        };
        if (op.kind==Command::Kind::Text) {
            bool fit=op.face==Face::Display || op.face==Face::Serif;
            out<<"<svg"; frame(); out<<" overflow=\"hidden\"><text x=\""<<(op.center?"50%":"0")
               <<"\" y=\"50%\" dominant-baseline=\"central\" text-anchor=\""<<(op.center?"middle":"start")
               <<"\" font-family=\""<<(op.face==Face::Mono ? "monospace" : op.face==Face::Serif ? "serif" : "sans-serif")
               <<"\" font-size=\""<<op.pixels<<"\"";
            if (fit) out<<" textLength=\""<<w<<"\" lengthAdjust=\"spacingAndGlyphs\"";
            if (op.face==Face::Bold || op.face==Face::Display) out<<" font-weight=\"800\"";
            if (op.face==Face::Serif) out<<" font-style=\"italic\"";
            fill(); out<<">"<<escape(op.text)<<"</text></svg>\n";
        } else if (op.kind==Command::Kind::Image && urls.contains(op.sprite.atlas)) {
            auto s=op.sprite.source;
            out<<"<svg"; frame();
            out<<" viewBox=\""<<s.x<<' '<<s.y<<' '<<s.w<<' '<<s.h
               <<"\" preserveAspectRatio=\"none\" overflow=\"hidden\" opacity=\""<<op.opacity
               <<"\"><image href=\""<<escape(urls.at(op.sprite.atlas))<<"\"/></svg>\n";
        } else {
            out<<"<rect"; frame(); fill(); out<<" rx=\""<<op.radius<<"\"/>\n";
        }
    }
    out<<"</svg>\n";
    return out.str();
}
}
