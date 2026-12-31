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
    auto [first,length]=ValidatedText{value,count}.range(start,std::min(end,count));
    return value.substr(first,length);
}

int AccessibleText::character(int offset) const {
    if (offset<0 || offset>=count) return -1;
    auto rest=std::string_view(value).substr(ValidatedText{value,count}.byteAt(offset));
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

static int scalarCount(std::string_view validated) {
    int count=0;
    while (validated.size()>=8) {
        count+=scalarStartsIn8(validated.data());
        validated.remove_prefix(8);
    }
    for (auto byte:validated) count+=!continuationByte(byte);
    return count;
}

TextChange AccessibleText::changeFrom(const AccessibleText& before) const {
    std::string_view a(before.value), b(value);
    auto source=a.size()<=b.size() ? a : b;
    int total=a.size()<=b.size() ? before.count : count;
    // Match the prefix first, even with repeated text. Round both matches
    // inward to scalar boundaries before counting or exposing any bytes.
    constexpr std::size_t block=256;
    std::size_t prefix=0,suffix=0;
    while (source.size()-prefix>=block && a.substr(prefix,block)==b.substr(prefix,block)) prefix+=block;
    while (prefix<source.size() && a[prefix]==b[prefix]) ++prefix;
    if (prefix==source.size()) return {total,before.count,count,prefix,0};
    while (prefix && continuationByte(a[prefix])) --prefix;
    auto limit=source.size()-prefix;
    while (limit-suffix>=block &&
           a.substr(a.size()-suffix-block,block)==b.substr(b.size()-suffix-block,block)) suffix+=block;
    while (suffix<limit && a[a.size()-suffix-1]==b[b.size()-suffix-1]) ++suffix;
    while (suffix && continuationByte(a[a.size()-suffix])) --suffix;

    // Use the shorter version's known count to skip its largest region.
    int start,tail;
    if (source.size()==std::size_t(total)) {
        start=int(prefix);
        tail=int(suffix);
    } else {
        auto left=source.substr(0,prefix), right=source.substr(source.size()-suffix);
        auto middle=source.substr(prefix,limit-suffix);
        if (prefix>suffix && prefix>middle.size()) {
            tail=scalarCount(right);
            start=total-tail-scalarCount(middle);
        } else {
            start=scalarCount(left);
            tail=suffix>middle.size() ? total-start-scalarCount(middle) : scalarCount(right);
        }
    }
    return {start,before.count-tail,count-tail,prefix,suffix};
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
