#include "drawing.hpp"
#include "editor.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace tessel {
static void standard(Painter& f, const RowSnapshot& row) {
    auto r = row.bounds;
    if (row.role != Role::Button) {
        f.text(r,row.text,row.pixels,row.color,false);
        return;
    }
    if (row.focused)
        f.rounded({r.x-2,r.y-2,r.w+4,r.h+4},0x2b86c5,11);
    f.rounded(r,row.pressed ? 0x164c48 : row.hovered ? 0x117c70 : 0x11665f,9);
    float offset = std::max(0.f,(r.h-row.pixels*1.4f)/2);
    f.text({r.x,r.y+offset,r.w,r.h-offset},row.text,row.pixels,0xffffff,true);
}

namespace detail {
struct Drawing final : Painter {
    struct Command {
        ct_rect bounds;
        std::uint32_t color;
        float radius;
        int pixels; // zero for a rounded rectangle
        bool centered;
        std::string label;
    };
    std::vector<Command> commands;
    bool field = false;
    static void validate(ct_rect r) {
        if (!std::isfinite(r.x) || !std::isfinite(r.y) || !std::isfinite(r.w) ||
            !std::isfinite(r.h) || r.w < 0 || r.h < 0)
            throw std::invalid_argument("invalid drawing bounds");
    }
    void rounded(ct_rect r, std::uint32_t color, float radius) override {
        validate(r);
        if (!std::isfinite(radius) || radius < 0) throw std::invalid_argument("invalid radius");
        commands.push_back({r,color,radius,0,false,{}});
    }
    void text(ct_rect r, const std::string& s, int px, std::uint32_t color, bool center) override {
        validate(r);
        if (px < 1 || px > 256) throw std::invalid_argument("invalid text size");
        commands.push_back({r,color,0,px,center,s});
    }
};
std::shared_ptr<const Drawing> draw(const RowSnapshot& row, const RowPaint& custom) {
    auto drawing = std::make_shared<Drawing>();
    if (custom) custom(*drawing,row);
    else if (row.editor) drawing->field=true;
    else standard(*drawing,row);
    return drawing;
}
}

void paint(Painter& f, const Snapshot& view) {
    detail::paintMeasured(f,view,{});
}
void detail::paintMeasured(Painter& f, const Snapshot& view,const Advance& measure) {
    for (const auto& row : view.rows) {
        if (row.bounds.w <= 0 || row.bounds.h <= 0) continue;
        if (row.editor && (!row.drawing || row.drawing->field)) {
            paintField(f,row,measure);
            continue;
        }
        if (!row.drawing) { standard(f,row); continue; }
        for (auto& cmd : row.drawing->commands) {
            if (cmd.pixels) f.text(cmd.bounds,cmd.label,cmd.pixels,cmd.color,cmd.centered);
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
        out << "<svg overflow=\"hidden\"";
        box(r);
        out << "><text x=\"" << (center ? "50%" : "0") << "\" y=\"" << px
            << "\" text-anchor=\"" << (center ? "middle" : "start")
            << "\" font-size=\"" << px << "\" font-family=\"sans-serif\"";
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
