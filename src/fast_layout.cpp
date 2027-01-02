#include "fast_internal.hpp"
#include <algorithm>
#include <cmath>

namespace tessel::fast::internal {
const Layout* choose(const Program& p,int width,int height) {
    // Rules are sorted by width limit, with portrait first on ties.
    // A height alternative must beat a later catch-all desktop layout.
    for (const auto& l:p.layouts)
        if ((width<=l.maxWidth || (l.orHeight && height<=l.orHeight)) &&
            (!l.portrait || width<=height)) return &l;
    return nullptr;
}
float scale(const Program& p,const Layout* l,int width,int height) {
    return std::min(float(width)/(l?l->width:p.width),float(height)/(l?l->height:p.height));
}

float layerScale(const Program& p,const Layer& l,int width,int height) {
    const auto& b=p.widgets[l.panel].bounds;
    auto margin=std::min({12.f,width*.05f,height*.05f});
    return std::min({1.f,(width-2*margin)/b.w,(height-2*margin)/b.h});
}
void arrange(const Program& p,int width,int height,std::span<ct_rect> bounds) {
    if (bounds.size()!=p.widgets.size()) throw std::logic_error("Fast owns its view rows");
    auto l=choose(p,width,height);
    auto s=scale(p,l,width,height);
    auto dx=std::max(0.f,width-s*(l?l->width:p.width));
    auto dy=std::max(0.f,height-s*(l?l->height:p.height));
    auto base=[&](std::span<ct_rect> dest) {
        for (std::size_t i=0;i<bounds.size();++i) {
            auto b=p.widgets[i].bounds;
            dest[i]=bounds[i].h ? ct_rect{dx/2+s*b.x,dy/2+s*b.y,s*b.w,s*b.h} : ct_rect{};
        }
    };
    auto alignLists=[&] {
        for (std::size_t i=0;i<bounds.size();++i) {
            const auto& w=p.widgets[i];
            auto& b=bounds[i];
            // Do not publish a sliver of an extra focusable row. A viewport
            // smaller than one pitch still has one clipped, usable target.
            if (w.kind==Kind::ListView && b.h>=w.rowHeight)
                b.h=std::floor(b.h/w.rowHeight)*w.rowHeight;
        }
    };
    if (!l && p.layers.empty()) {
        base(bounds);
        return alignLists();
    }
    // Column supplies the committed visibility heights. Collapse hidden grid
    // cells without changing keys, event routes, or the graph's focus order.
    std::vector<ct_rect> result(bounds.size());
    if (!l || l->inherit) base(result);
    if (l) for (const auto& group:l->groups) {
        if (group.guard && !bounds[*group.guard].h) {
            for (auto i:group.rows) result[i]={};
            continue;
        }
        auto b=group.bounds;
        auto extra=group.anchor==Anchor::Stretch ? dx : 0.f;
        float x=s*b.x;
        if (group.anchor==Anchor::Right) x+=dx;
        if (group.anchor==Anchor::Center) x+=dx/2;
        float y=s*b.y+dy/2;
        const float gap=group.gap*s;
        const float cell=(s*b.w+extra-gap*(group.columns-1))/group.columns;
        int visible=0;
        for (auto i:group.rows) {
            if (!bounds[i].h) continue;
            float left=x+(cell+gap)*(visible%group.columns);
            float top=y+(s*b.h+gap)*(visible/group.columns);
            result[i]={left,top,cell,s*b.h};
            ++visible;
        }
    }
    // Overlay geometry is local. It cannot consume page tracks or inherit a
    // desktop artboard's scale in a narrow viewport.
    for (const auto& layer:p.layers) {
        if (!bounds[layer.panel].h) continue;
        auto margin=std::min({12.f,width*.05f,height*.05f});
        auto k=layerScale(p,layer,width,height);
        auto panel=p.widgets[layer.panel].bounds;
        float w=panel.w*k,h=panel.h*k;
        float x=(width-w)/2,y=(height-h)/2;
        if (layer.anchor && result[*layer.anchor].h>0) {
            auto b=result[*layer.anchor];
            x=b.x+b.w/2>width*.5f ? b.x+b.w-w : b.x;
            y=b.y+b.h+6;
            if (y+h+margin>height && b.y>height-b.y-b.h) y=b.y-6-h;
            x=std::clamp(x,margin,std::max(margin,width-margin-w));
            y=std::clamp(y,margin,std::max(margin,height-margin-h));
        }
        for (auto i=layer.panel;i<layer.end;++i) {
            auto b=p.widgets[i].bounds;
            result[i]=bounds[i].h ? ct_rect{x+b.x*k,y+b.y*k,b.w*k,b.h*k} : ct_rect{};
        }
    }
    std::ranges::copy(result,bounds.begin());
    alignLists();
}
}
