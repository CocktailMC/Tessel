#include "editor.hpp"
#include "utf8.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>

namespace tessel::detail {
static bool printableAscii(unsigned char byte) { return byte>=32 && byte<127; }

// The caller has at least eight bytes. memcpy allows unaligned labels and
// the repeated masks work in either byte order. A high bit marks non-ASCII.
// For ASCII, adding one flags DEL and the first byte below space borrows
// on subtraction, setting its high bit even if the borrow propagates.
static bool printableWord(const char* data) {
    std::uint64_t word;
    std::memcpy(&word,data,sizeof word);
    constexpr std::uint64_t ones=0x0101010101010101ULL;
    return ((word | (word+ones) | (word-32*ones)) & (128*ones))==0;
}

int validateText(std::string_view bytes) {
    bool valid=true;
    int count=0;
    while (!bytes.empty()) {
        if (printableAscii(bytes.front())) {
            std::size_t n=0;
            while (bytes.size()-n>=8 && printableWord(bytes.data()+n)) n+=8;
            while (n<bytes.size() && printableAscii(bytes[n])) ++n;
            if (n>std::size_t(std::numeric_limits<int>::max()-count))
                throw std::length_error("text too long");
            count+=int(n);
            bytes.remove_prefix(n);
            if (bytes.empty()) break;
        }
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
std::size_t ValidatedText::byteAt(int offset) const {
    assert(offset>=0 && offset<=count);
    if (bytes.size()==std::size_t(count)) return std::size_t(offset); // ASCII
    auto rest=bytes;
    bool backward=offset>count-offset;
    int skip=backward ? count-offset : offset;
    // Eight starts need at least eight bytes, so the load stays in bounds.
    while (skip>=8) {
        skip-=scalarStartsIn8(rest.data()+(backward ? rest.size()-8 : 0));
        if (backward) rest.remove_suffix(8);
        else rest.remove_prefix(8);
    }
    if (backward) {
        while (skip--) rest.remove_suffix(lastScalarBytes(rest).size());
        return rest.size();
    }
    // A word can split a scalar whose start we already counted.
    while (!rest.empty() && continuationByte(rest.front())) rest.remove_prefix(1);
    return bytes.size()-rest.size()+detail::byteAt(rest,skip);
}
ValidatedText::Range ValidatedText::range(int first,int last) const {
    assert(first>=0 && first<=last && last<=count);
    // Resolve the endpoint nearest an edge, then use that boundary when
    // locating the other endpoint. A full selection needs no scan.
    if (first<=count-last) {
        auto start=byteAt(first);
        auto tail=ValidatedText{bytes.substr(start),count-first};
        return {start,tail.byteAt(last-first)};
    }
    auto end=byteAt(last);
    auto start=ValidatedText{bytes.substr(0,end),last}.byteAt(first);
    return {start,end-start};
}
Editor::Editor(std::string initial)
    :value(std::move(initial)),length(validateText(value)),anchor(length),caret(length) {}
bool validEdit(EditKind kind,bool hasText,int start,int length,bool extend) {
    using enum EditKind;
    if (kind==Undo || kind==Redo || kind==SegmentLeft || kind==SegmentRight)
        return !hasText && (start==-1 || start==0) && length==0 &&
               (!extend || kind==SegmentLeft || kind==SegmentRight);
    return kind>=Insert && kind<=Compose && (!hasText || kind==Insert || kind==Compose);
}

// A graph tick and a clipboard preview must never mutate committed history.
// Copy only a bounded index on writes. Moving the caret shares the entire log.
struct Editor::History {
    struct Change {
        std::size_t byte;
        std::string removed, inserted;
        int beforeLength, anchor, caret, afterLength, afterCaret;
        std::size_t bytes() const { return removed.size()+inserted.size(); }
    };
    static constexpr std::size_t maxChanges=128, maxBytes=2*1024*1024;
    std::vector<std::shared_ptr<const Change>> entries;
    std::size_t cursor=0; // first entry available for redo
};

static void remember(Editor& state,std::size_t byte,std::string_view removed,std::string_view inserted,
                     int afterLength,int afterCaret) {
    using History=Editor::History;
    if (removed==inserted) return;
    // An untracked change invalidates every earlier byte position. It must
    // still edit the field even when the replacement alone exceeds the cap.
    if (removed.size()>History::maxBytes || inserted.size()>History::maxBytes-removed.size()) {
        state.history.reset();
        return;
    }
    auto next=std::make_shared<History>();
    if (state.history) {
        const auto& prior=*state.history;
        auto budget=History::maxBytes-removed.size()-inserted.size();
        auto first=prior.cursor;
        while (first && prior.cursor-first<History::maxChanges-1) {
            auto bytes=prior.entries[first-1]->bytes();
            if (bytes>budget) break;
            budget-=bytes;
            --first;
        }
        next->entries.reserve(prior.cursor-first+1);
        next->entries.insert(next->entries.end(),prior.entries.begin()+first,prior.entries.begin()+prior.cursor);
    }
    next->entries.push_back(std::make_shared<const History::Change>(
        byte,std::string(removed),std::string(inserted),state.length,state.anchor,state.caret,afterLength,afterCaret));
    next->cursor=next->entries.size();
    state.history=std::move(next);
}

static void restore(Editor& state,bool redo) {
    const auto& prior=state.history;
    if (!prior || (redo ? prior->cursor==prior->entries.size() : !prior->cursor)) return;
    auto next=std::make_shared<Editor::History>(*prior);
    const auto& change=*next->entries[redo ? next->cursor++ : --next->cursor];
    if (redo) {
        state.value.replace(change.byte,change.removed.size(),change.inserted);
        state.length=change.afterLength;
        state.anchor=state.caret=change.afterCaret;
    } else {
        state.value.replace(change.byte,change.inserted.size(),change.removed);
        state.length=change.beforeLength;
        state.anchor=change.anchor;
        state.caret=change.caret;
    }
    state.history=std::move(next);
}

// Path delimiters and spaces separate runs. Keep adjacent CJK scalars,
// combining marks and emoji together without relying on the process locale.
static bool segmentSeparator(char32_t cp) {
    switch (cp) {
    case U' ': case 0xa0: case 0x1680: case 0x202f: case 0x205f: case 0x3000:
    case U'/': case U'\\': case U'.': case U'_': case U'-': case U':':
    case U'／': case U'＼': case U'．': case U'＿': case U'－': case U'：':
    case U'，': case U'。': case U'、': return true;
    default: return cp>=0x2000 && cp<=0x200a;
    }
}
static int segmentBoundary(const Editor& state,bool left) {
    std::string_view rest=state.value;
    int position=state.caret;
    auto byte=ValidatedText{rest,state.length}.byteAt(position);
    rest=left ? rest.substr(0,byte) : rest.substr(byte);
    bool inSegment=false;
    while (!rest.empty()) {
        char32_t cp;
        if (left) {
            auto last=lastScalarBytes(rest);
            rest.remove_suffix(last.size());
            cp=nextScalar(last);
        } else cp=nextScalar(rest);
        if (segmentSeparator(cp)) {
            if (inSegment) break;
        } else inSegment=true;
        position+=left ? -1 : 1;
    }
    return position;
}

Editor reduceEdit(Editor state,const TextEdit& e) {
    using enum EditKind;
    // A captured pointer can send many Place events on a long pasted line.
    // Only replacements change the validated length.
    auto& text=state.value;
    auto& n=state.length;
    auto& anchor=state.anchor;
    auto& caret=state.caret;
    int lo=std::min(anchor,caret), hi=std::max(anchor,caret);
    auto move=[&](int i) {
        caret=i;
        if (!e.extend) anchor=i;
    };
    switch (e.kind) {
    case Undo: case Redo: restore(state,e.kind==Redo); break;
    case Home: move(0); break;
    case End: move(n); break;
    case Place: move(std::clamp(e.start,0,n)); break;
    case SegmentLeft: case SegmentRight: {
        bool left=e.kind==SegmentLeft;
        move(!e.extend && lo!=hi ? (left ? lo : hi) : segmentBoundary(state,left));
        break;
    }
    case Left: move(!e.extend && lo!=hi ? lo : std::max(0,caret-1)); break;
    case Right: move(!e.extend && lo!=hi ? hi : caret<n ? caret+1 : n); break;
    case SelectAll: anchor=0; caret=n; break;
    case Insert: case DeleteForward: case Backspace: {
        if (lo==hi && e.kind==Backspace && lo>0) --lo;
        if (lo==hi && e.kind==DeleteForward && hi<n) ++hi;
        auto inserted=validateText(e.text);
        if (inserted>std::numeric_limits<int>::max()-(n-(hi-lo))) throw std::length_error("text too long");
        auto [start,length]=ValidatedText{text,n}.range(lo,hi);
        auto removed=std::string_view(text).substr(start,length);
        remember(state,start,removed,e.text,n-(hi-lo)+inserted,lo+inserted);
        text.replace(start,removed.size(),e.text);
        n=n-(hi-lo)+inserted;
        anchor=caret=lo+inserted;
        break;
    }
    case Compose: break;
    }
    return state;
}

float FieldLayout::x(int offset) const {
    if (gap && offset>gap->start) {
        if (offset<gap->end) return line.x+(stops[gap->start]+stops[gap->start+1])/2;
        offset-=gap->end-gap->start-1;
    }
    return line.x+stops[std::clamp(offset-first,0,int(stops.size())-1)];
}
int FieldLayout::hit(float x) const {
    std::size_t i=0;
    while (i+1<stops.size() && x>=line.x+(stops[i]+stops[i+1])/2) ++i;
    int pos=first+int(i);
    if (gap && pos>gap->start) pos+=gap->end-gap->start-1;
    return pos;
}
// The caller supplies a scalar offset and its corresponding UTF-8 boundary.
// Fit backwards from the right edge or start exactly at the left edge.
static void fitField(FieldLayout& out,std::string_view display,int pixels,const Advance& measure,bool alignRight) {
    auto advance=[&](char32_t before,char32_t cp) {
        // SVG uses an estimate. Native measurements use the same font as ct_text.
        if (measure) return float(std::max(0,measure(pixels,before,cp)));
        return pixels*(cp<128 ? 0.6f : 1.f);
    };
    int edge=out.first, first=edge;
    auto begin=out.firstByte;
    char32_t following=0;
    float tail=0;
    while (alignRight && first>0) {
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
        begin=ValidatedText{display.substr(0,begin),first}.byteAt(out.caret);
        first=out.caret;
    }
    out.first=first;
    out.firstByte=begin;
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
    out.hasSuffix=end<display.size();
}
void FieldLayout::reveal(const RowSnapshot& row,int position,const Advance& measure) {
    if (!gap) return;
    // A drag needs contiguous stops. Keep the clicked end in view when
    // replacing the preview with the original text.
    FieldLayout next{};
    next.line=line;
    next.anchor=anchor;
    next.caret=position;
    if (position>=gap->end) {
        next.first=gap->length;
        next.firstByte=row.text.size();
    }
    fitField(next,row.text,row.pixels,measure,true);
    *this=std::move(next);
}
bool FieldLayout::canScroll(int direction) const {
    return line.w>0 && (direction<0 ? first>0 : direction>0 && hasSuffix);
}
FieldLayout FieldLayout::scroll(const RowSnapshot& row,int direction,const Advance& measure) const {
    if (!canScroll(direction)) throw std::logic_error("no hidden text in scroll direction");
    // The drag is cancelled on text changes and composition. Step from the
    // cached boundary without decoding a potentially large offscreen prefix.
    std::string_view text=row.text;
    FieldLayout next{};
    next.line=line;
    next.anchor=anchor;
    if (direction<0) {
        next.first=first-1;
        next.firstByte=firstByte-lastScalarBytes(text.substr(0,firstByte)).size();
    } else {
        next.first=first+int(stops.size());
        auto rest=text.substr(firstByte+visible.size());
        nextScalar(rest);
        next.firstByte=text.size()-rest.size();
    }
    next.caret=next.first;
    fitField(next,text,row.pixels,measure,direction>0);
    // Proportional glyphs can reveal more than one stop. Keep the active
    // edge consistent with the hit on release at the same pointer position.
    if (direction>0) next.caret=next.first+int(next.stops.size()-1);
    return next;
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
        auto [start,length]=ValidatedText{display,count}.range(out.begin,end);
        composed.assign(display);
        composed.replace(start,length,edit.preedit);
        display=composed;
        count=count-(end-out.begin)+composing;
        out.end=out.begin+composing;
        out.caret=out.begin+edit.start;
        out.anchor=out.caret+edit.length;
    }
    // Keep both ends of a selection visible when they fit, even on a
    // backwards drag. Composition always follows the IME caret.
    int edge=edit.preedit.empty() ? std::max(out.caret,out.anchor) : out.caret;
    // Keep a click near the end stable after release. Fitting only up to
    // the caret would immediately hide the character on its right.
    if (row.focused && !composing && out.caret==out.anchor &&
        edge>count-edge && edge<count && count-edge<=out.line.w) {
        FieldLayout tail{};
        tail.line=out.line;
        tail.first=tail.caret=count;
        tail.firstByte=display.size();
        fitField(tail,display,row.pixels,measure,true);
        if (tail.first<=edge) {
            tail.caret=tail.anchor=edge;
            return tail;
        }
    }
    out.first=row.focused ? edge : 0;
    out.firstByte=ValidatedText{display,count}.byteAt(out.first);
    fitField(out,display,row.pixels,measure,true);
    if (!row.focused && !composing && out.hasSuffix) {
        LineEnds ends;
        auto shortened=fitLine(display,out.line.w,row.pixels,measure,&ends);
        // A literal ellipsis may occur in either end. Use the boundaries
        // from fitting, never the spelling of the preview.
        auto head=validateText(display.substr(0,ends.prefix));
        auto tail=validateText(display.substr(display.size()-ends.suffix));
        if (head>=2 && tail>=2) {
            FieldLayout preview{};
            preview.line=out.line;
            preview.caret=out.caret;
            preview.anchor=out.anchor;
            fitField(preview,shortened,row.pixels,measure,false);
            if (!preview.hasSuffix) {
                preview.gap=FieldLayout::Gap{head,count-tail,count};
                return preview;
            }
        }
    }
    return out;
}
void paintField(Painter& p,const RowSnapshot& row,const FieldLayout& layout,FieldColors colors) {
    auto r=row.bounds;
    p.rounded(r,row.focused ? colors.focus : colors.border,8);
    float edge=row.focused ? 2.f : 1.f;
    if (r.w<=edge*2 || r.h<=edge*2) return;
    p.rounded({r.x+edge,r.y+edge,r.w-edge*2,r.h-edge*2},row.enabled ? colors.paper : 0xe8eeec,7);
    auto line=layout.line;
    if (line.w<1 || line.h<1) return;
    float h=std::min(line.h,row.pixels*1.35f);
    auto x=layout.x(layout.caret);
    if (row.focused && layout.caret!=layout.anchor) {
        auto a=layout.x(layout.anchor);
        p.rounded({std::min(x,a),line.y,std::abs(x-a),h},colors.selection,1);
    }
    if (row.text.empty() && row.editor->preedit.empty()) p.text(line,row.name,row.pixels,colors.muted,false);
    else if (layout.gap) p.singleLine(line,row.text,row.pixels,colors.ink.value_or(row.color),false);
    else p.text(line,layout.visible,row.pixels,colors.ink.value_or(row.color),false);
    if (row.focused) {
        if (layout.end>layout.begin) {
            auto left=layout.x(layout.begin);
            p.rounded({left,line.y+h-2,layout.x(layout.end)-left,2},colors.focus,0);
        }
        p.rounded({x,line.y,2,h},colors.caret,0);
    }
}
}
