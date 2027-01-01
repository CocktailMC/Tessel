#include "drawing.hpp"
#include "editor.hpp"
#include "utf8.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace tessel {
static double estimatedAdvance(int px,char32_t cp) {
    return px*(cp<128 ? 0.6 : 1.);
}
static std::string fit(std::string_view label,float width,int px,const detail::Advance& measure,
                       const LineCaption* caption,detail::LineEnds* ends=nullptr) {
    using namespace detail;
    if (label.empty() || width<1) return {};
    // Match the integer width passed to native layout. Reserve at least a
    // pixel per scalar so zero-advance input cannot defeat the scan bound.
    const double limit=std::floor(width);
    auto advance=[&](char32_t before,char32_t cp)->double {
        if (measure) return std::max(1,measure(px,before,cp));
        return estimatedAdvance(px,cp);
    };
    auto rest=label;
    double used=0;
    double titleWidth=0;
    char32_t titleEnd=0;
    char32_t previous=0;
    while (!rest.empty()) {
        bool valid=true;
        auto cp=nextScalar(rest,&valid);
        if (!valid || !singleLineScalar(cp)) break;
        used+=advance(previous,cp);
        if (used>limit) break;
        if (rest.empty()) return std::string(label);
        if (caption && label.size()-rest.size()==caption->title.size()) {
            titleWidth=used;
            titleEnd=cp;
        }
        previous=cp;
    }
    constexpr char32_t dots=U'…';
    auto title=caption ? std::string_view(caption->title) : std::string_view{};
    if (caption && !titleEnd) {
        auto fits=[&](std::string_view candidate) {
            if (candidate.empty()) return false;
            double size=0;
            char32_t last=0;
            auto part=candidate;
            while (!part.empty()) {
                bool valid=true;
                auto cp=nextScalar(part,&valid);
                if (!valid || !singleLineScalar(cp)) return false;
                size+=advance(last,cp);
                if (size>limit) return false;
                last=cp;
            }
            title=candidate;
            titleWidth=size;
            titleEnd=last;
            return true;
        };
        if (!fits(caption->compact) && !std::ranges::any_of(caption->alternatives,fits)) {
            if (caption->alternatives.empty())
                return fitLine(caption->compact.empty() ? title : caption->compact,width,px,measure);
            return advance(0,dots)<=limit ? "…" : "";
        }
        if (label.size()==caption->title.size()) return std::string(title);
    }
    auto marker=advance(titleEnd,dots);
    if (titleWidth+marker>limit) return std::string(title);

    // Grow the suffix backwards, accounting for the pair crossing the
    // ellipsis. Only inspect the two visible ends, even for a very long path.
    auto head=caption ? label.substr(caption->title.size()) : label;
    auto available=caption ? limit-titleWidth-marker : (limit-marker)/2;
    double suffix=0,pairs=0;
    char32_t following=0;
    while (!head.empty()) {
        auto bytes=lastScalarBytes(head);
        auto size=bytes.size();
        bool valid=true;
        auto cp=nextScalar(bytes,&valid);
        if (!valid || !bytes.empty() || !singleLineScalar(cp)) break;
        if (following) pairs+=advance(cp,following);
        auto candidate=advance(dots,cp)+pairs;
        if (candidate>available) break;
        suffix=candidate;
        following=cp;
        head.remove_suffix(size);
    }
    if (caption) {
        std::string result(title);
        result+="…";
        result.append(label.substr(caption->title.size()+head.size()));
        return result;
    }
    rest=head;
    previous=0;
    used=0;
    std::size_t prefix=0;
    while (!rest.empty()) {
        bool valid=true;
        auto cp=nextScalar(rest,&valid);
        if (!valid || !singleLineScalar(cp) || rest.empty()) break;
        used+=advance(previous,cp);
        if (used+advance(cp,dots)+suffix>limit) break;
        prefix=head.size()-rest.size();
        previous=cp;
    }
    std::string result(label.substr(0,prefix));
    result+="…";
    result.append(label.substr(head.size()));
    if (ends) *ends={prefix,label.size()-head.size()};
    return result;
}

std::string detail::fitLine(std::string_view label,float width,int px,const Advance& measure,LineEnds* ends) {
    if (ends) *ends={};
    return fit(label,width,px,measure,nullptr,ends);
}
std::string detail::fitCaption(std::string_view label,const LineCaption& caption,float width,int px,const Advance& measure) {
    bool valid=!caption.title.empty() && label.starts_with(caption.title);
    return fit(label,width,px,measure,valid ? &caption : nullptr);
}
void Painter::singleLine(ct_rect r,const std::string& s,int px,std::uint32_t color,bool center) {
    text(r,detail::fitLine(s,r.w,px,{}),px,color,center);
}
void Painter::captionLine(ct_rect r,const std::string& s,const LineCaption& caption,int px,std::uint32_t color) {
    text(r,detail::fitCaption(s,caption,r.w,px,{}),px,color,false);
}

static void standard(Painter& f, const RowSnapshot& row) {
    auto r = row.bounds;
    if (row.role != Role::Button) {
        f.text(r,row.text,row.pixels,row.color,false);
        return;
    }
    if (row.focused)
        f.rounded({r.x-2,r.y-2,r.w+4,r.h+4},0x2b86c5,11);
    f.rounded(r,row.pressed ? 0x164c48 : row.hovered ? 0x117c70 : row.selected.value_or(false) ? 0x164c48 : 0x11665f,9);
    float offset = std::max(0.f,(r.h-row.pixels*1.4f)/2);
    ct_rect box{r.x,r.y+offset,r.w,r.h-offset};
    if (row.position) f.singleLine(box,row.text,row.pixels,0xffffff,true);
    else f.text(box,row.text,row.pixels,0xffffff,true);
}

namespace detail {
struct Drawing {
    struct Command {
        ct_rect bounds;
        std::uint32_t color;
        float radius;
        int pixels; // zero for a rounded rectangle
        bool centered;
        std::string label;
        bool line=false, useRowText=false;
        std::unique_ptr<LineCaption> caption{};
    };
    std::vector<Command> commands;
    bool field = false;
};
// Only the recorder borrows the row. A retained command can refer to the
// snapshot's full label without owning another copy or a pointer to it.
struct Recorder final : Painter {
    Drawing& drawing;
    const RowSnapshot& row;
    Recorder(Drawing& drawing,const RowSnapshot& row) : drawing(drawing),row(row) {}
    static void validate(ct_rect r) {
        if (!std::isfinite(r.x) || !std::isfinite(r.y) || !std::isfinite(r.w) ||
            !std::isfinite(r.h) || r.w < 0 || r.h < 0)
            throw std::invalid_argument("invalid drawing bounds");
    }
    void rounded(ct_rect r, std::uint32_t color, float radius) override {
        validate(r);
        if (!std::isfinite(radius) || radius < 0) throw std::invalid_argument("invalid radius");
        drawing.commands.push_back({r,color,radius,0,false,{}});
    }
    void text(ct_rect r, const std::string& s, int px, std::uint32_t color, bool center) override {
        validate(r);
        if (px < 1 || px > 256) throw std::invalid_argument("invalid text size");
        drawing.commands.push_back({r,color,0,px,center,s});
    }
    void singleLine(ct_rect r,const std::string& s,int px,std::uint32_t color,bool center) override {
        validate(r);
        if (px < 1 || px > 256) throw std::invalid_argument("invalid text size");
        bool same=&s==&row.text;
        drawing.commands.push_back({r,color,0,px,center,same ? std::string{} : s,true,same});
    }
    void captionLine(ct_rect r,const std::string& s,const LineCaption& caption,int px,std::uint32_t color) override {
        singleLine(r,s,px,color,false);
        drawing.commands.back().caption=std::make_unique<LineCaption>(caption);
    }
};
std::shared_ptr<const Drawing> draw(const RowSnapshot& row, const RowPaint& custom) {
    auto drawing = std::make_shared<Drawing>();
    Recorder recorder(*drawing,row);
    if (custom) custom(recorder,row);
    else if (row.editor) drawing->field=true;
    else standard(recorder,row);
    return drawing;
}
}

void paint(Painter& f, const Snapshot& view) {
    detail::paintMeasured(f,view,{});
}
void detail::paintMeasured(Painter& f, const Snapshot& view,const Advance& measure,const FieldLayout* focused) {
    for (const auto& row : view.rows) {
        if (row.bounds.w <= 0 || row.bounds.h <= 0) continue;
        if (row.editor && (!row.drawing || row.drawing->field)) {
            if (row.focused && focused) paintField(f,row,*focused);
            else paintField(f,row,layoutField(row,measure));
            continue;
        }
        if (!row.drawing) { standard(f,row); continue; }
        for (auto& cmd : row.drawing->commands) {
            if (cmd.caption) f.captionLine(cmd.bounds,cmd.useRowText ? row.text : cmd.label,
                                           *cmd.caption,cmd.pixels,cmd.color);
            else if (cmd.line) f.singleLine(cmd.bounds,cmd.useRowText ? row.text : cmd.label,
                                     cmd.pixels,cmd.color,cmd.centered);
            else if (cmd.pixels) f.text(cmd.bounds,cmd.label,cmd.pixels,cmd.color,cmd.centered);
            else f.rounded(cmd.bounds,cmd.color,cmd.radius);
        }
    }
}

namespace {
struct Svg final : Painter {
    std::ostringstream out;
    Svg() { out.imbue(std::locale::classic()); }
    void box(ct_rect r) {
        out << " x=\"" << r.x << "\" y=\"" << r.y << "\" width=\"" << r.w
            << "\" height=\"" << r.h << "\"";
    }
    void fill(std::uint32_t rgb) {
        out << " fill=\"#" << std::hex << std::setfill('0') << std::setw(6)
            << (rgb & 0xffffff) << std::dec << "\"";
    }
    void rounded(ct_rect r,std::uint32_t color,float radius) override {
        out << "<rect";
        box(r);
        fill(color);
        out << " rx=\"" << radius << "\"/>\n";
    }
    void text(ct_rect r,const std::string& s,int px,std::uint32_t color,bool center) override {
        label(r,s,px,color,center,0);
    }
    void singleLine(ct_rect r,const std::string& s,int px,std::uint32_t color,bool center) override {
        auto visible=detail::fitLine(s,r.w,px,{});
        label(r,visible,px,color,center,visible!=s ? std::floor(r.w) : 0);
    }
    void captionLine(ct_rect r,const std::string& s,const LineCaption& caption,int px,std::uint32_t color) override {
        auto visible=detail::fitCaption(s,caption,r.w,px,{});
        double length=0;
        if (visible!=s) {
            if (visible==caption.title || visible==caption.compact || visible=="…" ||
                std::ranges::find(caption.alternatives,visible)!=caption.alternatives.end()) {
                // Keep a complete count within its measured width even with
                // a different viewer font. Do not stretch it to fill the box.
                std::string_view rest=visible;
                while (!rest.empty()) length+=estimatedAdvance(px,detail::nextScalar(rest));
            } else length=std::floor(r.w);
        }
        label(r,visible,px,color,false,length);
    }
    void label(ct_rect r,const std::string& s,int px,std::uint32_t color,bool center,double length) {
        out << "<svg overflow=\"hidden\"";
        box(r);
        out << "><text x=\"" << (center ? "50%" : "0") << "\" y=\"" << px
            << "\" text-anchor=\"" << (center ? "middle" : "start")
            << "\" font-size=\"" << px << "\" font-family=\"sans-serif\"";
        // SVG viewers choose their own font. Fit the elided line to its
        // viewport so a wider fallback font cannot clip the retained suffix.
        if (length>0 && !s.empty())
            out << " textLength=\"" << length << "\" lengthAdjust=\"spacingAndGlyphs\"";
        fill(color);
        out << ">";
        for (unsigned char c : s) {
            if (c=='&') out << "&amp;";
            else if (c=='<') out << "&lt;";
            else if (c=='>') out << "&gt;";
            else if (c>=32 || c==9 || c==10 || c==13) out << c;
        }
        out << "</text></svg>\n";
    }
};
}
std::string svg(const Snapshot& view) {
    Svg canvas;
    canvas.out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << view.width
               << "\" height=\"" << view.height << "\" viewBox=\"0 0 " << view.width
               << ' ' << view.height << "\">\n<rect width=\"100%\" height=\"100%\" fill=\"#f5f8f7\"/>\n";
    paint(canvas,view);
    canvas.out << "</svg>\n";
    return canvas.out.str();
}
}
