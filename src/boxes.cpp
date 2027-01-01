#include "boxes.hpp"
#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace tessel {
namespace {
void dimension(float n) {
    if (!std::isfinite(n) || n<0 || n>=1e7f) throw std::invalid_argument("invalid box dimension");
}
}

Box Box::item(std::string name) {
    if (name.empty()) throw std::invalid_argument("empty box key");
    Box result(Kind::Item);
    result.key=std::move(name);
    return result;
}
Box Box::group(Kind kind,std::vector<Box> children) {
    if (children.empty()) throw std::invalid_argument("empty box group");
    Box result(kind);
    result.children=std::move(children);
    return result;
}
Box Box::row(std::vector<Box> children) { return group(Kind::Row,std::move(children)); }
Box Box::column(std::vector<Box> children) { return group(Kind::Column,std::move(children)); }
Box Box::grid(std::size_t n,std::vector<Box> children) {
    if (!n || n>std::size_t(std::numeric_limits<int>::max())) throw std::invalid_argument("invalid grid width");
    for (const auto& child:children)
        if (child.track) throw std::invalid_argument("grid cells use automatic tracks");
    auto result=group(Kind::Grid,std::move(children));
    result.columns=n;
    return result;
}
Box Box::fixed(float pixels) && {
    dimension(pixels);
    track=Track{0,pixels,pixels};
    return std::move(*this);
}
Box Box::flex(float weight,float minimum,float maximum) && {
    dimension(minimum);
    if (!(weight>0) || !std::isfinite(weight) || !(maximum>=minimum))
        throw std::invalid_argument("invalid flex constraints");
    track=Track{weight,minimum,maximum};
    return std::move(*this);
}
Box Box::gap(float pixels) && {
    dimension(pixels);
    if (kind==Kind::Item) throw std::invalid_argument("gap requires a group");
    spacing=pixels;
    return std::move(*this);
}

namespace detail {
void BoxPass::validate(const Box& root,const Keys& keys,bool allowRemoved) {
    if (root.track) throw std::invalid_argument("root box fills the viewport");
    std::unordered_set<std::string_view> used;
    auto visit=[&](auto& self,const Box& box,int depth)->void {
        if (depth>64) throw std::invalid_argument("too many nested layout groups");
        if (box.kind==Box::Kind::Item) {
            if (!used.insert(box.key).second) throw std::invalid_argument("duplicate layout key: "+box.key);
            if (!allowRemoved && !keys.contains(box.key)) throw std::invalid_argument("unknown layout key: "+box.key);
        }
        for (auto& child:box.children) self(self,child,depth+1);
    };
    visit(visit,root,0);
    for (auto& [key,index]:keys)
        if (!used.contains(key)) throw std::invalid_argument("missing layout key: "+key);
}

// Work on the layout boxes only. A million-item list still measures once.
bool BoxPass::measure(Cell& cell) const {
    auto& box=cell.box;
    using enum Box::Kind;
    if (box.kind==Item) {
        auto it=keys.find(box.key);
        if (it==keys.end()) return false;
        cell.index=it->second;
        cell.height=double(bounds[cell.index].h)+before[cell.index];
        return true;
    }
    auto spacing=box.spacing.value_or(gap);
    for (const auto& child:box.children) {
        Cell next{child};
        if (!measure(next)) continue;
        auto n=cell.children.size();
        if (box.kind==Column) {
            if (n) cell.height+=spacing;
            cell.height+=child.track ? child.track->minimum : next.height;
        } else if (box.kind==Grid) {
            if (n%box.columns==0) {
                if (n) cell.height+=spacing;
                cell.lines.push_back(0);
            }
            auto& line=cell.lines.back();
            if (next.height>line) {
                cell.height+=next.height-line;
                line=next.height;
            }
        } else cell.height=std::max(cell.height,next.height);
        cell.children.push_back(std::move(next));
    }
    return !cell.children.empty();
}

// Reserve natural/fixed lengths and flex minima, then distribute the surplus.
// Saturate capped tracks in order of extra pixels per unit of weight.
std::vector<double> BoxPass::lengths(const Cell& cell,double available) {
    struct Share { std::size_t index; double weight, limit, remaining; };
    std::vector<double> sizes;
    std::vector<Share> shares;
    for (auto& child:cell.children) {
        auto track=child.box.track;
        double base=track ? track->minimum : cell.box.kind==Box::Kind::Row ? 0 : child.height;
        double weight=track ? track->weight : cell.box.kind==Box::Kind::Row ? 1 : 0;
        available-=base;
        if (weight>0) {
            auto max=track ? track->maximum : std::numeric_limits<float>::infinity();
            shares.push_back({sizes.size(),weight,(max-base)/weight,0});
        }
        sizes.push_back(base);
    }
    if (available<=0 || shares.empty()) return sizes;
    if (!std::ranges::is_sorted(shares,{},&Share::limit))
        std::ranges::sort(shares,{},&Share::limit);
    // Suffix sums keep tiny weights alive after a large track saturates.
    double total=0;
    for (auto it=shares.rbegin();it!=shares.rend();++it) {
        total+=it->weight;
        it->remaining=total;
    }
    for (auto share:shares) {
        double add=std::min(available/share.remaining,share.limit)*share.weight;
        sizes[share.index]+=add;
        available=std::max(0.,available-add);
    }
    return sizes;
}

void BoxPass::place(const Cell& cell,Edges rect) const {
    auto& box=cell.box;
    using enum Box::Kind;
    if (box.kind==Item) {
        // Snap edges only at the leaf. Rounding individual track widths
        // accumulates drift and can leave gaps on odd-sized viewports.
        float x=float(std::round(rect.left));
        float y=float(std::round(std::min(rect.top+before[cell.index],rect.bottom)));
        bounds[cell.index]={x,y,float(std::round(rect.right))-x,float(std::round(rect.bottom))-y};
        return;
    }
    // Clip every child to its own parent before assigning descendant boxes.
    auto x=[&](double offset){return std::clamp(rect.left+offset,rect.left,rect.right);};
    auto y=[&](double offset){return std::clamp(rect.top+offset,rect.top,rect.bottom);};
    double w=rect.right-rect.left,h=rect.bottom-rect.top;
    double spacing=box.spacing.value_or(gap);
    if (box.kind==Grid) {
        double width=std::max(0.,w-spacing*(box.columns-1))/box.columns;
        double top=0;
        for (std::size_t i=0;i<cell.children.size();++i) {
            auto height=cell.lines[i/box.columns];
            auto col=i%box.columns;
            auto left=col*(width+spacing);
            auto right=std::max(left,(col+1)*(width+spacing)-spacing);
            place(cell.children[i],{x(left),y(top),x(right),y(top+height)});
            if (col+1==box.columns) top+=height+spacing;
        }
        return;
    }
    bool horizontal=box.kind==Row;
    auto sizes=lengths(cell,(horizontal ? w : h)-spacing*(cell.children.size()-1));
    double offset=0;
    for (std::size_t i=0;i<sizes.size();++i) {
        double end=offset+sizes[i];
        place(cell.children[i],horizontal ? Edges{x(offset),rect.top,x(end),rect.bottom}
                                          : Edges{rect.left,y(offset),rect.right,y(end)});
        offset=end+spacing;
    }
}

void BoxPass::arrange(const Box& root,const Keys& keys,ColumnStyle style,int width,int height,
                      std::span<const float> before,std::span<ct_rect> bounds) {
    BoxPass pass{keys,style.gap,before,bounds};
    Cell top{root};
    double pad=style.padding;
    auto x=std::min(pad,double(width)),y=std::min(pad,double(height));
    if (pass.measure(top)) pass.place(top,{x,y,std::max(x,width-pad),std::max(y,height-pad)});
}
}
}
