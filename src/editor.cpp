#include "editor.hpp"
#include "utf8.hpp"
#include <algorithm>
#include <cmath>

namespace tessel::detail {
int validateText(std::string_view bytes) {
    bool valid=true;
    int count=0;
    while (!bytes.empty()) {
        auto cp=nextScalar(bytes,&valid);
        if (!valid || !singleLineScalar(cp))
            throw std::invalid_argument("expected single-line UTF-8");
        if (count==std::numeric_limits<int>::max()) throw std::length_error("text too long");
        ++count;
    }
    return count;
}
std::size_t byteAt(std::string_view bytes,int offset) {
    auto total=bytes.size();
    for (int i=0; i<offset && !bytes.empty(); ++i) nextScalar(bytes);
    return total-bytes.size();
}
Editor reduceEdit(Editor state,const TextEdit& e) {
    using enum EditKind;
    auto& [text,anchor,caret] = state;
    int n=validateText(text);
    int lo=std::min(anchor,caret), hi=std::max(anchor,caret);
    auto move=[&](int i) {
        caret=i;
        if (!e.extend) anchor=i;
    };
    switch (e.kind) {
    case Home: move(0); break;
    case End: move(n); break;
    case Place: move(std::clamp(e.start,0,n)); break;
    case Left: move(!e.extend && lo!=hi ? lo : std::max(0,caret-1)); break;
    case Right: move(!e.extend && lo!=hi ? hi : caret<n ? caret+1 : n); break;
    case SelectAll: anchor=0; caret=n; break;
    case Insert: case DeleteForward: case Backspace: {
        if (lo==hi && e.kind==Backspace && lo>0) --lo;
        if (lo==hi && e.kind==DeleteForward && hi<n) ++hi;
        auto inserted=validateText(e.text);
        if (inserted>std::numeric_limits<int>::max()-(n-(hi-lo))) throw std::length_error("text too long");
        auto start=byteAt(text,lo);
        text.replace(start,byteAt(text,hi)-start,e.text);
        anchor=caret=lo+inserted;
        break;
    }
    case Compose: break;
    }
    return state;
}

float FieldLayout::x(int offset) const {
    return line.x+stops[std::clamp(offset-first,0,int(stops.size())-1)];
}
int FieldLayout::hit(float x) const {
    for (std::size_t i=1;i<stops.size();++i)
        if (x<line.x+(stops[i-1]+stops[i])/2) return first+int(i)-1;
    return first+int(stops.size())-1;
}
FieldLayout layoutField(const RowSnapshot& row,const Advance& measure) {
    auto& edit=row.editor.value();
    int count=validateText(row.text);
    int composing=validateText(edit.preedit);
    if (edit.anchor<0 || edit.anchor>count || edit.caret<0 || edit.caret>count ||
        edit.start<0 || edit.start>composing || edit.length<0 || edit.length>composing-edit.start ||
        composing>std::numeric_limits<int>::max()-count)
        throw std::invalid_argument("invalid editor snapshot");
    auto r=row.bounds;
    float pad=std::min(10.f,r.w/2);
    float top=std::max(0.f,(r.h-row.pixels*1.4f)/2);
    FieldLayout out{};
    out.line={r.x+pad,r.y+top,std::max(0.f,r.w-2*pad-2),r.h-top};
    out.caret=edit.caret;
    out.anchor=edit.anchor;
    std::string_view display=row.text;
    std::string composed;
    if (!edit.preedit.empty()) {
        out.begin=std::min(edit.anchor,edit.caret);
        int end=std::max(edit.anchor,edit.caret);
        auto start=byteAt(display,out.begin);
        composed.assign(display);
        composed.replace(start,byteAt(display,end)-start,edit.preedit);
        display=composed;
        count=count-(end-out.begin)+composing;
        out.end=out.begin+composing;
        out.caret=out.begin+edit.start;
        out.anchor=out.caret+edit.length;
    }
    auto advance=[&](char32_t before,char32_t cp) {
        // SVG uses an estimate. Native measurements use the same font as ct_text.
        if (measure) return float(std::max(0,measure(row.pixels,before,cp)));
        return row.pixels*(cp<128 ? 0.6f : 1.f);
    };
    // Keep both ends of a selection visible when they fit, even on a
    // backwards drag. Composition always follows the IME caret.
    int edge=edit.preedit.empty() ? std::max(out.caret,out.anchor) : out.caret;
    int first=row.focused ? edge : 0;
    auto begin=first==count ? display.size() : byteAt(display,first);
    char32_t following=0;
    float tail=0;
    while (first>0) {
        auto bytes=lastScalarBytes(display.substr(0,begin));
        auto size=bytes.size();
        auto cp=nextScalar(bytes);
        if (first<edge) tail+=advance(cp,following);
        if (tail+advance(0,cp)>out.line.w) break;
        --first;
        begin-=size;
        following=cp;
    }
    if (first>out.caret) {
        first=out.caret;
        begin=byteAt(display,first);
    }
    out.first=first;
    out.stops.push_back(0);
    char32_t previous=0;
    auto end=begin;
    auto rest=display.substr(begin);
    while (!rest.empty()) {
        auto cp=nextScalar(rest);
        float next=out.stops.back()+advance(previous,cp);
        if (next>out.line.w) break;
        out.stops.push_back(next);
        end=display.size()-rest.size();
        previous=cp;
    }
    out.visible=display.substr(begin,end-begin);
    return out;
}
void paintField(Painter& p,const RowSnapshot& row,const FieldLayout& layout) {
    auto r=row.bounds;
    p.rounded(r,row.focused ? 0x117c70 : 0xb9cecb,8);
    float edge=row.focused ? 2.f : 1.f;
    if (r.w<=edge*2 || r.h<=edge*2) return;
    p.rounded({r.x+edge,r.y+edge,r.w-edge*2,r.h-edge*2},row.enabled ? 0xffffff : 0xe8eeec,7);
    auto line=layout.line;
    if (line.w<1 || line.h<1) return;
    float h=std::min(line.h,row.pixels*1.35f);
    auto x=layout.x(layout.caret);
    if (row.focused && layout.caret!=layout.anchor) {
        auto a=layout.x(layout.anchor);
        p.rounded({std::min(x,a),line.y,std::abs(x-a),h},0xc6e9e3,1);
    }
    if (row.text.empty() && row.editor->preedit.empty()) p.text(line,row.name,row.pixels,0x637a77,false);
    else p.text(line,layout.visible,row.pixels,row.color,false);
    if (row.focused) {
        if (layout.end>layout.begin) {
            auto left=layout.x(layout.begin);
            p.rounded({left,line.y+h-2,layout.x(layout.end)-left,2},0x117c70,0);
        }
        p.rounded({x,line.y,2,h},0x11665f,0);
    }
}
}
