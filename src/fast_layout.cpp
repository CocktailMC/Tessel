#include "fast_internal.hpp"
#include <algorithm>

namespace tessel::fast::internal {
const Layout* choose(const Program& p,int width,int height) {
    // Narrowest matching interval wins. A portrait override wins a tie.
    for (const auto& l:p.layouts)
        if (width<=l.maxWidth && (!l.portrait || width<=height)) return &l;
    return nullptr;
}
float scale(const Program& p,const Layout* l,int width,int height) {
    return std::min(float(width)/(l?l->width:p.width),float(height)/(l?l->height:p.height));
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
    if (!l) return base(bounds);
    // Column supplies the committed visibility heights. Collapse hidden grid
    // cells without changing keys, event routes, or the graph's focus order.
    std::vector<ct_rect> result(bounds.size());
    if (l->inherit) base(result);
    for (const auto& group:l->groups) {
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
    std::ranges::copy(result,bounds.begin());
}
}
