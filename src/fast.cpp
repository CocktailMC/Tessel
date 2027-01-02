#include "fast_data.hpp"
#include "fast_navigation.hpp"
#include "editor.hpp"
#include "selection_button.hpp"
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
    case Spring: p.scale=1-.24f*k*k*std::cos(3*pi*t); p.opacity=ease; break;
    case ZoomOut: p.scale=1+.15f*k*k; p.opacity=ease; break;
    case Glide: p.x=-28*k*k; p.y=18*k*k; p.opacity=ease; break;
    case Crossfade: p.opacity=t*t*(3-2*t); break;
    case Smooth: p.reveal=t*t*(3-2*t); break;
    }
    return p;
}

namespace {
struct FramePlan {
    int delay=-1;
    void request(int ms=0) {
        if (ms>=0 && (delay<0 || ms<delay)) delay=ms;
    }
    void transition(std::uint64_t elapsed,int wait) {
        request(elapsed<std::uint64_t(wait) ? wait-int(elapsed) : 0);
    }
};
struct Track {
    float start=0, end=0;
    std::uint64_t changed=0;
    float update(std::uint64_t time, float target, Transition transition, bool snap, FramePlan& frames) {
        auto current=[&] {
            auto elapsed=time-changed;
            if (!transition.duration || elapsed>=std::uint64_t(transition.duration+transition.delay)) return end;
            if (elapsed<=std::uint64_t(transition.delay)) return start;
            float t=float(elapsed-transition.delay)/transition.duration;
            if (transition.motion==Motion::Smooth) t=evaluate(Motion::Smooth,t).reveal;
            return std::lerp(start,end,t);
        };
        if (snap) start=end=target;
        if (end!=target) { start=current(); end=target; changed=time; }
        auto result=current();
        if (result!=end) frames.transition(time-changed,transition.delay);
        return result;
    }
};
struct Player {
    Track hover, selection, progress;
    bool shown=false;
    std::optional<std::uint64_t> entry;
    std::string image, prior;
    std::uint64_t swapped=0;
    Index notification=0;
};
std::string folded(std::string value) {
    for (auto& c:value) if (c>='A' && c<='Z') c=char(c+'a'-'A');
    return value;
}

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
    States values;
    Captions strings;
    std::map<std::string,EventOut<Unit>> outputs;
    std::map<std::string,DataSource> sources;
    std::map<std::string,ListBinding> lists;
    std::map<std::string,EventOut<Index>> selectionClicks;
    std::vector<std::size_t> offsets;
    bool arranged=false;
    Navigation navigation;
    Notifications notices;
    std::vector<Player> players;
    std::vector<std::size_t> order;
    detail::LayerStack drawn;
    std::optional<std::uint64_t> last;
    int frameDelay=-1;
    std::optional<EventOut<Index>> themeInput;
    std::vector<Widget> styled;
    Palette colors;
    Index currentTheme=-1;
    int lastWidth=-1,lastHeight=-1;
    std::size_t capacity=0;

    void appearance(const Snapshot& snapshot,const Layout* l,float s) {
        Index id=themeInput ? g.read(values.at("Theme")) : 0;
        if (id==currentTheme && lastWidth==snapshot.width && lastHeight==snapshot.height) return;
        styled=p.widgets;
        if (themeInput) colors=p.themes.at(id);
        else colors.rgb[0]=p.background;
        if (l) for (const auto& group:l->groups) for (auto i:group.rows) {
            auto& w=styled[i];
            w.bounds=group.bounds;
            if (group.size) w.size=group.size;
            w.bounds.w=(group.bounds.w-group.gap*(group.columns-1))/group.columns;
            if (group.anchor==Anchor::Stretch && s>0)
                w.bounds.w+=std::max(0.f,snapshot.width/s-l->width)/group.columns;
        }
        for (auto& w:styled) {
            if (w.foreground!=Tone::Fixed) w.ink=colors[w.foreground];
            if (w.highlight!=Tone::Fixed) w.accent=colors[w.highlight];
            if (w.background!=Tone::Fixed && (themeInput || w.background!=Tone::Background))
                w.paper=colors[w.background];
        }
        currentTheme=id; lastWidth=snapshot.width; lastHeight=snapshot.height;
    }

    using Flag=ValueOut<bool>;
    Flag combine(Flag a,Flag b,std::string name,bool either=false) {
        auto op=g.combine<bool,bool,bool>(std::move(name),[either](bool l,bool r){ return either ? l||r : l&&r; });
        g.wire(a,op.left); g.wire(b,op.right);
        return op.out;
    }
    void visibility() {
        std::map<std::string,std::vector<Flag>> hits;
        std::map<std::string,Flag> empty;
        // Build result rows first so an empty state can depend on the same predicates.
        for (bool second:{false,true}) for (const auto& w:p.widgets) {
            if (second==w.emptyFor.empty()) continue;
            std::optional<Flag> show;
            int seq=0;
            auto require=[&](Flag condition) {
                if (!show) show=condition;
                else show=combine(*show,condition,w.key+"/and"+std::to_string(seq++));
            };
            if (w.layer) {
                auto visible=g.map<Index,bool>(w.key+"/layer",[](Index open){return open!=0;});
                g.wire(values.at(p.layers.at(w.layer-1).name+".Open"),visible.in);
                require(visible.out);
            }
            for (const auto& match:w.visible) {
                auto test=g.map<Index,bool>(w.key+"/visible"+std::to_string(seq++),
                    [match](Index value){return match.matches(value);});
                g.wire(values.at(match.state),test.in);
                require(test.out);
            }
            if (!w.filter.empty()) {
                auto test=g.map<std::string,bool>(w.key+"/filter",
                    [haystack=folded(w.text.literal+" "+w.detail.literal)](const auto& query) {
                        return haystack.find(folded(query))!=std::string::npos;
                    });
                g.wire(strings.at(w.filter),test.in);
                require(test.out);
                hits[w.filter].push_back(*show);
            }
            if (second) {
                if (!empty.contains(w.emptyFor)) {
                    auto& matches=hits.at(w.emptyFor);
                    std::string prefix=w.emptyFor+"/result";
                    int n=0;
                    while (matches.size()>1) {
                        std::vector<Flag> next;
                        for (std::size_t i=0;i<matches.size();i+=2)
                            next.push_back(i+1==matches.size() ? matches[i] :
                                combine(matches[i],matches[i+1],prefix+std::to_string(n++),true));
                        matches=std::move(next);
                    }
                    auto none=g.map<bool,bool>(prefix+"Empty",[](bool b){return !b;});
                    g.wire(matches.front(),none.in);
                    empty.emplace(w.emptyFor,none.out);
                }
                require(empty.at(w.emptyFor));
            }
            if (!show && w.kind==Kind::ListView)
                view.bindHeight(w.key,g.source(w.key+"/viewport",w.bounds.h));
            if (show) {
                auto height=g.map<bool,float>(w.key+"/visibility",[h=w.bounds.h](bool on){return on?h:0.f;});
                g.wire(*show,height.in);
                view.bindHeight(w.key,height.out);
            }
        }
    }

    explicit Impl(std::string_view code) : p(parse(code)), players(p.widgets.size()) {
        for (const auto& [id,text]:p.strings) strings.emplace(id,g.source("fast/strings/"+id,text));
        for (const auto& [id,value]:p.progress) {
            auto source=g.source("fast/percent/"+id,value);
            values.emplace(id,source);
            auto caption=g.map<Index,std::string>("fast/format/"+id,[](Index n) {
                return std::to_string(n)+"%";
            });
            g.wire(source,caption.in);
            strings.emplace(id,caption.out);
        }
        for (const auto& id:p.sources)
            sources.emplace(id,DataSource::build(g,id,values,strings));
        std::map<std::string,EventOut<Unit>> clicks;
        std::map<std::string,KeyedListPorts> listPorts;
        std::map<std::string,detail::SelectionButton> selectionButtons;
        std::map<std::string,ValueIn<std::string>> captions;
        for (const auto& w:p.widgets) {
            RowStyle style{w.bounds.h,w.size,w.ink};
            if (w.kind==Kind::ListView) {
                style.height=float(w.rowHeight);
                listPorts.emplace(w.key,view.keyedList(w.key,style,0,"—"));
            } else if (w.kind==Kind::SearchBox) {
                auto box=view.searchBox(w.key,w.text.literal,{},style);
                strings.emplace(w.key,box.value);
                clicks.emplace(w.key,box.submit);
            } else if (!w.requiresSelection.empty()) {
                selectionButtons.emplace(w.key,detail::SelectionButton::add(view,w.key,w.text.literal,style));
            } else if (w.button()) clicks.emplace(w.key,view.button(w.key,w.text.literal,style).activate);
            else if (w.text.state.empty()) view.text(w.key,w.text.literal,style);
            else captions.emplace(w.key,view.textLabel(w.key,style));
            using detail::Semantic;
            if (w.kind==Kind::Toast) detail::LayerRoutes::tag(view,w.key,Semantic::Notification);
            if (w.layer) {
                const auto& layer=p.layers[w.layer-1];
                if (w.key==layer.name)
                    detail::LayerRoutes::tag(view,w.key,layer.anchor ? Semantic::Menu : Semantic::Dialog);
                else if (layer.anchor && w.kind==Kind::MenuItem)
                    detail::LayerRoutes::tag(view,w.key,Semantic::MenuItem);
            }
        }
        auto triggerClick=[&](const std::string& key,EventOut<Index> accepted) {
            auto trigger=g.filterMap<Index,Unit>(key+"/trigger",[](Index){return Unit{};});
            g.wire(accepted,trigger.in,Policy::Immediate);
            clicks.emplace(key,trigger.out);
        };
        for (const auto& w:p.widgets) {
            if (w.kind==Kind::ListView) {
                auto list=sources.at(w.items).bind(view,w,listPorts.at(w.key),values,strings);
                lists.emplace(w.key,list);
                triggerClick(w.key,list.activated);
            } else if (!w.requiresSelection.empty()) {
                const auto& button=selectionButtons.at(w.key);
                g.wire(values.at(w.requiresSelection+".Key"),button.key);
                auto accepted=lists.at(w.requiresSelection).guard(g,w.key,button.request);
                selectionClicks.emplace(w.key,accepted);
                triggerClick(w.key,accepted);
            }
        }
        std::map<std::string,std::vector<EventOut<Unit>>> events;
        std::map<std::string,std::vector<EventOut<Index>>> actions;
        std::vector<EventOut<Index>> nav,alerts;
        std::vector<std::size_t> messages;
        for (std::size_t i=0;i<p.wires.size();++i) {
            auto& w=p.wires[i];
            if (w.action.empty()) { events[w.target].push_back(clicks.at(w.source)); continue; }
            if (!w.message.state.empty()) {
                messages.push_back(i); // bind after the table indices exist
                continue;
            }
            if (w.type==Wire::Target::Data) {
                auto effect=g.effect<Unit>("fast/load/"+std::to_string(i),
                    [this,&source=sources.at(w.target),reload=w.action=="Reload"](Unit) {
                        if (reload) source.reload(g);
                        else source.cancel(g);
                    });
                g.wire(clicks.at(w.source),effect,p.actionPolicy());
                continue;
            }
            auto op=g.filterMap<Unit,Index>("fast/wire"+std::to_string(i),[i](Unit){return Index(i);});
            g.wire(clicks.at(w.source),op.in,Policy::Immediate);
            if (w.type==Wire::Target::Notices) alerts.push_back(op.out);
            else if (w.type!=Wire::Target::Ordinary) nav.push_back(op.out);
            else actions[w.target].push_back(op.out);
        }
        for (const auto& name:p.events) {
            auto key="fast/out/"+name;
            auto out=join(g,key,events[name]);
            if (p.actionPolicy()==Policy::Batched && !events[name].empty()) {
                auto dispatch=g.filterMap<Unit,Unit>(key+"/dispatch",std::identity{});
                g.wire(out,dispatch.in,Policy::Batched);
                out=dispatch.out;
            }
            outputs.emplace(name,out);
        }
        if (!p.themes.empty()) {
            themeInput=g.events<Index>("fast/themeRequest");
            actions["Theme"].push_back(*themeInput);
        }
        std::map<std::string,ValueIn<ResetKey>> resets;
        for (const auto& [id,initial]:p.initial) {
            auto reduce=[this](Index old,Index op) {
                if (op<0) return -(op+1); // a host theme request
                const auto& w=p.wires.at(op);
                if (w.action=="Set") return w.value;
                return (old+(w.action=="Next" ? 1 : w.value-1))%w.value;
            };
            auto bind=[&](auto state) {
                g.wire(join(g,"fast/input/"+id,actions[id]),state.in,p.actionPolicy());
                values.emplace(id,state.value);
            };
            if (p.resets.contains(id)) {
                auto state=g.resetFold<ResetKey,Index,Index>("fast/state/"+id,
                    [initial](const ResetKey&){return initial;},reduce);
                resets.emplace(id,state.reset);
                bind(state);
            } else bind(g.fold<Index,Index>("fast/state/"+id,initial,reduce));
        }
        // Bind after all states exist. Batched value wires compare the final
        // tuple once, after actions, including changes to other reset folds.
        for (const auto& [id,inputs]:p.resets) {
            auto base="fast/reset/"+id+"/";
            auto first=g.map<Index,ResetKey>(base+"0",[](Index n){return ResetKey{n};});
            g.wire(values.at(inputs.front()),first.in);
            auto key=first.out;
            for (std::size_t i=1;i<inputs.size();++i) {
                auto add=g.combine<ResetKey,Index,ResetKey>(base+std::to_string(i),
                    [i](ResetKey key,Index n){key[i]=n; return key;});
                g.wire(key,add.left);
                g.wire(values.at(inputs[i]),add.right);
                key=add.out;
            }
            g.wire(key,resets.at(id));
        }
        if (!p.navigator.empty() || !p.layers.empty())
            navigation.build(p,view,values,join(g,"fast/nav/triggers",nav));
        if (!p.inbox.empty()) {
            std::vector<EventOut<std::string>> posts;
            for (auto i:messages) {
                const auto& w=p.wires[i];
                const auto& b=w.message;
                auto name="fast/wire"+std::to_string(i);
                if (b.table.empty()) {
                    const auto& list=lists.at(b.state);
                    auto accepted=w.source==b.state ? list.activated : selectionClicks.at(w.source);
                    posts.push_back(list.notice(g,name,accepted,b.literal));
                } else {
                    // A table caption uses the index from the displayed batch.
                    auto text=g.filterMapWith<Index,Unit,std::string>(name,
                        [prefix=b.literal,&table=p.tables.at(b.table)](Index n,Unit) {
                            return noticeText(prefix,table.at(n));
                        });
                    g.wire(values.at(b.state),text.left,Policy::Batched);
                    g.wire(clicks.at(w.source),text.right,Policy::Immediate);
                    posts.push_back(text.out);
                }
            }
            std::optional<EventOut<std::string>> boundPosts;
            if (!posts.empty()) boundPosts=join(g,"fast/notifications/captions",std::move(posts));
            notices.build(p,view,values,strings,join(g,"fast/notifications/triggers",alerts),boundPosts);
        }
        visibility();
        for (const auto& w:p.widgets) {
            if (!w.selected.state.empty()) {
                auto match=g.map<Index,bool>(w.key+"/matches",[match=w.selected](Index i){return match.matches(i);});
                g.wire(values.at(w.selected.state),match.in);
                view.bindSelected(w.key,match.out);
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
            arrange(p,width,height,bounds);
            arranged=true;
        });
    }
    std::string lookup(const Binding& b) const {
        return b.table.empty() ? b.literal : p.tables.at(b.table).at(g.read(values.at(b.state)));
    }
    Picture sample(std::uint64_t now,bool reduce,const std::function<int(int,char32_t,char32_t)>& measure) {
        const auto& snapshot=view.snapshot();
        // One graph control can project zero or many rows. Only walk the
        // published slice, never the backing model, even for overlay ordering.
        auto rows=std::span(snapshot.rows);
        if (!lists.empty()) {
            offsets.resize(p.widgets.size()+1);
            std::size_t cursor=0;
            for (std::size_t i=0;i<p.widgets.size();++i) {
                const auto& w=p.widgets[i];
                offsets[i]=cursor;
                if (w.kind==Kind::ListView) {
                    while (cursor<rows.size() && rows[cursor].position &&
                           std::string_view(rows[cursor].key).substr(0,rows[cursor].key.find('/'))==w.key)
                        ++cursor;
                } else ++cursor;
            }
            offsets.back()=cursor;
        }
        if (!arranged || rows.size()!=(lists.empty()?p.widgets.size():offsets.back()) || snapshot.frame!=g.frame())
            throw std::logic_error("update the Fast column before sampling");
        if (last && now<*last) throw std::invalid_argument("Fast clock moved backwards");
        auto layout=choose(p,snapshot.width,snapshot.height);
        auto s=scale(p,layout,snapshot.width,snapshot.height);
        appearance(snapshot,layout,s);
        FramePlan frames;
        Picture pic{snapshot.width,snapshot.height,false,{}};
        pic.commands.reserve(capacity);
        pic.commands.push_back({Command::Kind::Box,{0,0,float(pic.width),float(pic.height)},colors[Tone::Background]});
        auto layers=navigation.stack ? g.read(*navigation.stack) : detail::LayerStack{};
        if (order.empty() || drawn!=layers) {
            order.clear();
            for (std::size_t i=0;i<players.size();++i) {
                if (!p.widgets[i].layer) order.push_back(i);
                else if (p.widgets[i].kind!=Kind::ListView && !rows[lists.empty()?i:offsets[i]].bounds.h)
                    players[i]={};
            }
            for (const auto& entry:layers.entries) {
                auto& layer=p.layers.at(entry.id-1);
                for (auto i=layer.panel;i<layer.end;++i) order.push_back(i);
            }
            drawn=std::move(layers);
        }
        for (auto i:order) {
            const auto& w=styled[i];
            if (w.kind==Kind::ListView) {
                renderList(pic,w,rows.subspan(offsets[i],offsets[i+1]-offsets[i]),colors,measure);
                continue;
            }
            const auto& r=rows[lists.empty()?i:offsets[i]];
            auto& a=players[i];
            if (r.bounds.w<=0 || r.bounds.h<=0) { a={}; continue; }
            auto unit=s;
            if (w.layer) {
                const auto& layer=p.layers.at(w.layer-1);
                unit=layerScale(p,layer,pic.width,pic.height);
                if (i==layer.panel) {
                    if (!layer.anchor) pic.commands.push_back({Command::Kind::Box,
                        {0,0,float(pic.width),float(pic.height)},0x070912,0,{},0,Face::Normal,false,{},.49f});
                    auto b=r.bounds;
                    pic.commands.push_back({Command::Kind::Box,
                        {b.x-3,b.y+3,b.w+6,b.h+4},0x080a12,12,{},0,Face::Normal,false,{},.18f});
                    pic.commands.push_back({Command::Kind::Box,
                        {b.x-1,b.y-1,b.w+2,b.h+2},colors[Tone::Border],11});
                }
            }
            if (w.kind==Kind::Toast && notices.active && w.text.state==p.inbox+".Message") {
                auto id=g.read(*notices.active);
                if (a.notification!=id) { a.notification=id; a.entry=last ? now : 0; }
            }
            auto key=lookup(w.image);
            bool selected=r.selected.value_or(false);
            if (!a.shown || key!=a.image) {
                if (a.shown && w.change.motion==Motion::Crossfade && !reduce) {
                    a.prior=a.image;
                    a.swapped=now;
                } else a.entry=last ? now : 0;
                a.image=key;
            }
            auto target=w.progress.empty() ? w.value : g.read(values.at(w.progress));
            // Keep tracks current while entering, but do not wake for changes
            // that cannot be seen until the entry delay has elapsed.
            FramePlan tracks;
            auto progress=a.progress.update(now,float(target)/100,w.change,!a.shown || reduce,tracks);
            auto hover=a.hover.update(now,r.hovered,w.hover,reduce,tracks);
            auto selection=a.selection.update(now,selected,{Motion::Underline,180,0},!a.shown || reduce,tracks);
            a.shown=true;
            Pose pose{};
            if (a.entry) {
                auto elapsed=now-*a.entry;
                if (reduce || !w.enter.duration || elapsed>=std::uint64_t(w.enter.delay+w.enter.duration)) {
                    // Restoring motion must not hide an already revealed item.
                    a.entry.reset();
                } else {
                    frames.transition(elapsed,w.enter.delay);
                    if (elapsed<std::uint64_t(w.enter.delay)) continue;
                    pose=evaluate(w.enter.motion,float(elapsed-w.enter.delay)/w.enter.duration);
                }
            }
            frames.request(tracks.delay);
            if (!reduce && hover>0) {
                auto fx=evaluate(w.hover.motion,hover);
                pose.y+=fx.y; pose.x+=fx.x; pose.scale*=fx.scale; pose.underline=fx.underline;
            }
            if (r.pressed && !reduce) pose.scale*=.97f;
            Item item{r.bounds,r.text,lookup(w.detail),lookup(w.note),key.empty() ? Sprite{} : p.sprites.at(key),
                      selected,r.focused,r.pressed,hover,selection,pose};
            item.row=&r; item.measure=&measure;
            if (r.focused && r.editor) item.drag=detail::TextDrag::held(view);
            item.progress=progress;
            if (!reduce && (w.kind==Kind::Spinner || w.kind==Kind::Skeleton)) {
                item.phase=float(now%1200)/1200;
                frames.request();
            }
            if (!a.prior.empty()) {
                auto since=now-a.swapped;
                if (reduce || since>=std::uint64_t(w.change.delay+w.change.duration)) a.prior.clear();
                else {
                    auto old=item;
                    old.image=p.sprites.at(a.prior);
                    auto t=std::max(0.f,float(since)-w.change.delay)/w.change.duration;
                    auto alpha=evaluate(Motion::Crossfade,t).opacity;
                    old.pose.opacity*=1-alpha;
                    render(pic,w,old,unit,colors);
                    item.pose.opacity*=alpha;
                    frames.transition(since,w.change.delay);
                }
            }
            render(pic,w,item,unit,colors);
        }
        capacity=std::max(capacity,pic.commands.size());
        frameDelay=frames.delay;
        pic.animating=frameDelay>=0;
        last=now;
        return pic;
    }
};

Scene::Scene(std::string_view source) : impl(std::make_unique<Impl>(source)) {}
Scene::~Scene()=default;
const std::string& Scene::name() const { return impl->p.name; }
void Scene::setTheme(std::string_view name) {
    auto& all=impl->p.themes;
    auto it=std::ranges::find(all,name,&Palette::name);
    if (it==all.end()) throw std::invalid_argument("unknown theme: "+std::string(name));
    graph().emit(*impl->themeInput,-Index(it-all.begin())-1);
}
std::string Scene::theme() const {
    return impl->themeInput ? impl->p.themes.at(impl->g.read(state("Theme"))).name : "Default";
}
std::string Scene::layout() const {
    auto& snapshot=impl->view.snapshot();
    auto l=choose(impl->p,snapshot.width,snapshot.height);
    return l ? l->name : "Default";
}
void Scene::setProgress(std::string_view name,int percent) {
    if (percent<0 || percent>100 || !impl->p.progress.contains(std::string(name)))
        throw std::invalid_argument("expected declared percent field and value 0..100");
    graph().set(state(name),Index(percent));
}
void Scene::setItems(std::string_view name,ListModel items) {
    impl->sources.at(std::string(name)).set(graph(),std::move(items));
}
void Scene::loadAsync(std::string_view name,Loader loader) {
    if (!loader) throw std::invalid_argument("expected a data loader");
    auto& source=impl->sources.at(std::string(name));
    source.loader=std::move(loader);
    source.reload(graph());
}
void Scene::reload(std::string_view name) { impl->sources.at(std::string(name)).reload(graph()); }
void Scene::cancelLoad(std::string_view name) { impl->sources.at(std::string(name)).cancel(graph()); }
ValueOut<ListModel> Scene::items(std::string_view name) const {
    return impl->sources.at(std::string(name)).rows;
}
EventOut<Index> Scene::activated(std::string_view name) const {
    return impl->lists.at(std::string(name)).activated;
}
EventOut<Index> Scene::selectionClick(std::string_view name) const {
    return impl->selectionClicks.at(std::string(name));
}
void Scene::navigate(std::string_view name) {
    const auto& pages=impl->p.pages;
    auto it=std::ranges::find(pages,name);
    if (it==pages.end()) throw std::invalid_argument("unknown page: "+std::string(name));
    graph().emit(*impl->navigation.request,detail::LayerRoutes::go-Index(it-pages.begin()));
}
void Scene::back() {
    if (impl->navigation.request) graph().emit(*impl->navigation.request,detail::LayerRoutes::back);
}
void Scene::forward() {
    if (impl->navigation.request) graph().emit(*impl->navigation.request,detail::LayerRoutes::forward);
}
std::string Scene::page() const {
    auto& p=impl->p;
    return p.navigator.empty()?std::string{}:p.pages.at(impl->g.read(state(p.navigator)));
}
std::string Scene::activeLayer() const {
    auto id=impl->navigation.stack ? impl->g.read(*impl->navigation.stack).active() : 0;
    return id ? impl->p.layers.at(id-1).name : std::string{};
}
void Scene::notify(std::string message) {
    if (!impl->notices.post || message.empty() || message.size()>noticeBytes)
        throw std::invalid_argument("expected a notification center and 1..1024 bytes");
    detail::validateText(message);
    graph().emit(*impl->notices.post,std::move(message));
}
std::vector<Notification> Scene::notifications() const {
    if (!impl->notices.inbox) return {};
    return impl->g.read(*impl->notices.inbox).items;
}
int Scene::advanceTime(std::uint64_t now) {
    return impl->notices.advance(graph(),now,impl->p.timeout);
}
Column& Scene::column() { return impl->view; }
Graph& Scene::graph() { return impl->g; }
ValueOut<Index> Scene::state(std::string_view key) const { return impl->values.at(std::string(key)); }
ValueOut<std::string> Scene::text(std::string_view key) const { return impl->strings.at(std::string(key)); }
EventOut<Unit> Scene::event(std::string_view key) const { return impl->outputs.at(std::string(key)); }
Picture Scene::sample(std::uint64_t time,bool reduced) { return impl->sample(time,reduced,{}); }
int Scene::nextFrameDelay() const { return impl->frameDelay; }
Picture Scene::sampleMeasured(std::uint64_t time,bool reduced,const std::function<int(int,char32_t,char32_t)>& measure) {
    return impl->sample(time,reduced,measure);
}
}
