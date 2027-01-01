#include "fast_internal.hpp"
#include <algorithm>
#include <cmath>

namespace tessel::fast {
using namespace internal;

Pose evaluate(Motion m,float t) {
    if (!std::isfinite(t)) throw std::invalid_argument("non-finite progress");
    t=std::clamp(t,0.f,1.f);
    const float k=1-t, ease=1-k*k*k;
    constexpr float pi=3.14159265f;
    Pose p;
    using enum Motion;
    switch (m) {
    case None: break;
    case Fade: p.opacity=t; break;
    case Rise: p.y=36*(1-ease); p.opacity=ease; break;
    case Drop: p.y=-36*(1-ease); p.opacity=ease; break;
    case SlideLeft: p.x=64*(1-ease); p.opacity=ease; break;
    case SlideRight: p.x=-64*(1-ease); p.opacity=ease; break;
    case Zoom: p.scale=.82f+.18f*ease; p.opacity=ease; break;
    case Pop: p.scale=1+.32f*k*k*(1.7f-2.7f*k); p.opacity=ease; break;
    case Bounce: p.y=-32*k*std::abs(std::sin(3*pi*t)); break;
    case Shake: p.x=14*k*std::sin(6*pi*t); break;
    case Lift: p.y=-6*ease; break;
    case Press: p.scale=1-.045f*ease; break;
    case Pulse: p.scale=1+.05f*std::sin(pi*t); break;
    case Float: p.y=-12*std::sin(pi*t); break;
    case Wipe: p.reveal=ease; break;
    case Underline: p.underline=ease; break;
    case Grow: p.scale=1+.035f*ease; break;
    }
    return p;
}

namespace {
struct Track {
    float start=0, end=0;
    std::uint64_t changed=0;
    float update(std::uint64_t time, bool target, Transition transition, bool snap, bool& running) {
        auto current=[&] {
            auto elapsed=time-changed;
            if (!transition.duration || elapsed>=std::uint64_t(transition.duration+transition.delay)) return end;
            if (elapsed<=std::uint64_t(transition.delay)) return start;
            return std::lerp(start,end,float(elapsed-transition.delay)/transition.duration);
        };
        if (snap) start=end=float(target);
        if (end!=float(target)) { start=current(); end=float(target); changed=time; }
        auto result=current();
        running|=result!=end;
        return result;
    }
};
struct Player {
    Track hover, selection;
    bool shown=false;
    std::uint64_t entry=0;
    std::string image;
};
template<class T>
EventOut<T> join(Graph& g, std::string key, std::vector<EventOut<T>> pins) {
    if (pins.empty()) return g.events<T>(key+"/empty");
    // Immediate relays retain input order even with an uneven number of sources.
    int id=0;
    while (pins.size()>1) {
        std::vector<EventOut<T>> next;
        for (std::size_t i=0;i<pins.size();i+=2) {
            if (i+1==pins.size()) { next.push_back(pins[i]); break; }
            auto pair=g.merge<T>(key+"/join"+std::to_string(id++));
            g.wire(pins[i],pair.left,Policy::Immediate);
            g.wire(pins[i+1],pair.right,Policy::Immediate);
            next.push_back(pair.out);
        }
        pins=std::move(next);
    }
    return pins.front();
}
}

struct Scene::Impl {
    Program p;
    Graph g;
    Column view{g,{0,0}};
    std::map<std::string,ValueOut<Index>> values;
    std::map<std::string,ValueOut<std::string>> strings;
    std::map<std::string,EventOut<Unit>> outputs;
    std::vector<Player> players;
    std::optional<std::uint64_t> last;

    explicit Impl(std::string_view code) : p(parse(code)), players(p.widgets.size()) {
        for (const auto& [id,text]:p.strings) strings.emplace(id,g.source("fast/strings/"+id,text));
        std::map<std::string,EventOut<Unit>> clicks;
        std::map<std::string,ValueIn<std::string>> captions;
        for (const auto& w:p.widgets) {
            RowStyle style{w.bounds.h,w.size,w.ink};
            if (w.button()) clicks.emplace(w.key,view.button(w.key,w.text.literal,style).activate);
            else if (w.text.state.empty()) view.text(w.key,w.text.literal,style);
            else captions.emplace(w.key,view.textLabel(w.key,style));
        }
        std::map<std::string,std::vector<EventOut<Unit>>> events;
        std::map<std::string,std::vector<EventOut<Index>>> actions;
        for (std::size_t i=0;i<p.wires.size();++i) {
            auto& w=p.wires[i];
            if (w.action.empty()) { events[w.target].push_back(clicks.at(w.source)); continue; }
            auto op=g.filterMap<Unit,Index>("fast/wire"+std::to_string(i),[i](Unit){return Index(i);});
            g.wire(clicks.at(w.source),op.in,Policy::Immediate);
            actions[w.target].push_back(op.out);
        }
        for (const auto& name:p.events) outputs.emplace(name,join(g,"fast/out/"+name,events[name]));
        for (const auto& [id,initial]:p.initial) {
            auto state=g.fold<Index,Index>("fast/state/"+id,initial,[this](Index old,Index op) {
                const auto& w=p.wires.at(op);
                if (w.action=="Set") return w.value;
                return (old+(w.action=="Next" ? 1 : w.value-1))%w.value;
            });
            g.wire(join(g,"fast/input/"+id,actions[id]),state.in,Policy::Immediate);
            values.emplace(id,state.value);
        }
        for (const auto& w:p.widgets) {
            if (!w.selected.state.empty()) {
                auto match=g.map<Index,bool>(w.key+"/matches",[n=w.selected.value](Index i){return i==n;});
                g.wire(values.at(w.selected.state),match.in);
                view.bindSelected(w.key,match.out);
            }
            if (!w.visible.state.empty()) {
                auto height=g.map<Index,float>(w.key+"/visibility",[match=w.visible.value,h=w.bounds.h](Index i) {
                    return i==match ? h : 0.f;
                });
                g.wire(values.at(w.visible.state),height.in);
                view.bindHeight(w.key,height.out);
            }
            if (w.text.table.empty() && !w.text.state.empty()) {
                auto port=strings.at(w.text.state);
                if (w.button()) view.bindLabel(w.key,port);
                else g.wire(port,captions.at(w.key));
            } else if (!w.text.table.empty()) {
                auto text=g.map<Index,std::string>(w.key+"/lookup",[this,name=w.text.table](Index i) {
                    return p.tables.at(name).at(i);
                });
                g.wire(values.at(w.text.state),text.in);
                if (w.button()) view.bindLabel(w.key,text.out);
                else g.wire(text.out,captions.at(w.key));
            }
        }
        view.setLayout([this](int width,int height,std::span<ct_rect> bounds) {
            if (bounds.size()!=p.widgets.size()) throw std::logic_error("Fast owns its view rows");
            auto s=scale(width,height);
            auto dx=std::max(0.f,(width-s*p.width)/2),dy=std::max(0.f,(height-s*p.height)/2);
            for (std::size_t i=0;i<bounds.size();++i) {
                auto b=p.widgets[i].bounds;
                bounds[i]=bounds[i].h ? ct_rect{dx+s*b.x,dy+s*b.y,s*b.w,s*b.h} : ct_rect{};
            }
        });
    }
    float scale(int w,int h) const { return std::min(float(w)/p.width,float(h)/p.height); }
    std::string lookup(const Binding& b) const {
        return b.table.empty() ? b.literal : p.tables.at(b.table).at(g.read(values.at(b.state)));
    }
    Picture sample(std::uint64_t now,bool reduce) {
        const auto& snapshot=view.snapshot();
        if (snapshot.rows.size()!=p.widgets.size() || snapshot.frame!=g.frame())
            throw std::logic_error("update the Fast column before sampling");
        if (last && now<*last) throw std::invalid_argument("Fast clock moved backwards");
        auto s=scale(snapshot.width,snapshot.height);
        Picture pic{snapshot.width,snapshot.height,false,{}};
        pic.commands.push_back({Command::Kind::Box,{0,0,float(pic.width),float(pic.height)},p.background});
        for (std::size_t i=0;i<players.size();++i) {
            const auto& w=p.widgets[i];
            const auto& r=snapshot.rows[i];
            auto& a=players[i];
            if (r.bounds.w<=0 || r.bounds.h<=0) { a={}; continue; }
            auto key=lookup(w.image);
            bool selected=r.selected.value_or(false);
            if (!a.shown || key!=a.image) { a.entry=last ? now : 0; a.image=key; }
            auto hover=a.hover.update(now,r.hovered,w.hover,reduce,pic.animating);
            auto selection=a.selection.update(now,selected,{Motion::Underline,180,0},!a.shown || reduce,pic.animating);
            a.shown=true;
            auto elapsed=now-a.entry;
            Pose pose{};
            if (!reduce && w.enter.duration && elapsed<std::uint64_t(w.enter.delay+w.enter.duration)) {
                pic.animating=true;
                if (elapsed<std::uint64_t(w.enter.delay)) continue;
                pose=evaluate(w.enter.motion,float(elapsed-w.enter.delay)/w.enter.duration);
            }
            if (!reduce && hover>0) {
                auto fx=evaluate(w.hover.motion,hover);
                pose.y+=fx.y; pose.x+=fx.x; pose.scale*=fx.scale; pose.underline=fx.underline;
            }
            if (r.pressed && !reduce) pose.scale*=.97f;
            Item item{r.bounds,r.text,lookup(w.detail),lookup(w.note),key.empty() ? Sprite{} : p.sprites.at(key),
                      selected,r.focused,r.pressed,hover,selection,pose};
            render(pic,w,item,s);
        }
        last=now;
        return pic;
    }
};

Scene::Scene(std::string_view source) : impl(std::make_unique<Impl>(source)) {}
Scene::~Scene()=default;
const std::string& Scene::name() const { return impl->p.name; }
Column& Scene::column() { return impl->view; }
Graph& Scene::graph() { return impl->g; }
ValueOut<Index> Scene::state(std::string_view key) const { return impl->values.at(std::string(key)); }
ValueOut<std::string> Scene::text(std::string_view key) const { return impl->strings.at(std::string(key)); }
EventOut<Unit> Scene::event(std::string_view key) const { return impl->outputs.at(std::string(key)); }
Picture Scene::sample(std::uint64_t time,bool reduced) { return impl->sample(time,reduced); }
}
