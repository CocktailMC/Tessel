#include "access_text.hpp"
#include "editor.hpp"
#include "utf8.hpp"
#include <algorithm>

namespace tessel::detail {
AccessibleText::AccessibleText(const RowSnapshot& row)
    : value(row.text), count(validateText(value)), anchor(row.editor.value().anchor), caret(row.editor->caret) {}

std::string AccessibleText::slice(int start,int end) const {
    if (end==-1) end=count;
    if (start<0 || end<start || start>count) return {};
    auto first=byteAt(value,start);
    return value.substr(first,byteAt(value,std::min(end,count))-first);
}

int AccessibleText::character(int offset) const {
    if (offset<0 || offset>=count) return -1;
    auto rest=std::string_view(value).substr(byteAt(value,offset));
    return int(nextScalar(rest));
}

std::pair<int,int> AccessibleText::rangeAt(int offset,unsigned granularity) const {
    if (offset<0 || offset>count || granularity>4) return {-1,-1};
    if (granularity>=3) return {0,count}; // single line and paragraph
    if (offset==count) return {count,count};
    if (granularity==0) return {offset,offset+1};
    // Word runs start after whitespace. A sentence ends at terminal punctuation.
    // Keep trailing whitespace with the preceding run, including ideographic spaces.
    int start=0;
    bool boundary=false;
    std::string_view rest(value);
    for (int i=0;i<count;++i) {
        auto cp=nextScalar(rest);
        bool space=cp==' ' || cp==0xa0 || (cp>=0x2000 && cp<=0x200a) || cp==0x3000;
        if (!space && boundary) {
            if (i>offset) return {start,i};
            start=i;
            boundary=false;
        }
        if (granularity==1) boundary=space;
        else if (cp=='.' || cp=='!' || cp=='?' || cp==U'。' || cp==U'！' || cp==U'？') boundary=true;
    }
    return {start,count};
}

std::pair<int,int> AccessibleText::selection() const {
    return std::minmax(anchor,caret);
}

TextChange AccessibleText::changeFrom(const AccessibleText& before) const {
    // Trim equal scalars at both ends. UTF-8 encodings of distinct characters
    // can share leading or trailing bytes.
    std::string_view a(before.value), b(value);
    int start=0;
    while (!a.empty() && !b.empty()) {
        auto prev=a, next=b;
        if (nextScalar(prev)!=nextScalar(next)) break;
        a=prev;
        b=next;
        ++start;
    }
    auto last=[](std::string_view bytes) {
        auto i=bytes.size()-1;
        while (i && (static_cast<unsigned char>(bytes[i])&0xc0)==0x80) --i;
        return bytes.substr(i);
    };
    int suffix=0;
    while (!a.empty() && !b.empty()) {
        auto tail=last(a);
        if (tail!=last(b)) break;
        a.remove_suffix(tail.size());
        b.remove_suffix(tail.size());
        ++suffix;
    }
    return {start,before.count-suffix,count-suffix};
}

namespace {
bool edit(Column& ui,std::uint64_t id,int start,int end,std::optional<std::string> value,bool all=false) {
    const auto& rows=ui.snapshot().rows;
    auto row=std::ranges::find(rows,id,&RowSnapshot::id);
    if (row==rows.end() || !row->editor || !row->canFocus() || !row->editor->preedit.empty()) return false;
    int count=validateText(row->text);
    if (all) end=count;
    if (start<0 || start>count || end<0 || end>count) return false;
    if (value) {
        if (end<start || (!all && start==end && value->empty())) return false;
        try {
            if (validateText(*value)>std::numeric_limits<int>::max()-(count-(end-start))) return false;
        } catch (const std::invalid_argument&) { return false; }
        catch (const std::length_error&) { return false; }
    }
    if (!ui.focus(id)) return false;
    using enum EditKind;
    if (all) {
        if (!ui.editText({SelectAll})) return false;
    } else {
        if (!ui.editText({Place,{},start})) return false;
        if (end!=start && !ui.editText({Place,{},end,0,true})) return false;
    }
    if (!value) return true;
    return value->empty() ? ui.editText({Backspace}) : ui.editText({Insert,std::move(*value)});
}
}
bool setAccessibleText(Column& ui,std::uint64_t id,std::string value) {
    return edit(ui,id,0,0,std::move(value),true);
}
bool selectAccessibleText(Column& ui,std::uint64_t id,int anchor,int caret) {
    return edit(ui,id,anchor,caret,std::nullopt);
}
bool replaceAccessibleRange(Column& ui,std::uint64_t id,int start,int end,std::string value) {
    return edit(ui,id,start,end,std::move(value));
}
}
