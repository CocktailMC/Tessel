#include "fast_navigation.hpp"
#include "action_key.hpp"
#include "utf8.hpp"
#include <algorithm>

namespace tessel::fast::internal {
namespace {
using Routes=detail::LayerRoutes;
struct History {
    std::vector<std::size_t> pages{0};
    std::size_t cursor=0;
    detail::LayerStack stack;
    bool operator==(const History&) const = default;
};
History navigate(const Program& p,History state,Index op) {
    auto& stack=state.stack;
    const Wire* w=op>=0 ? &p.wires.at(op) : nullptr;
    if (w && w->type==Wire::Target::Layer && w->action=="Open") {
        auto id=std::size_t(w->value);
        if (std::ranges::find(stack.entries,id,&detail::LayerEntry::id)==stack.entries.end())
            stack.entries.push_back({id,w->source});
        return state;
    }
    if (w && w->action=="CloseAll") {
        if (stack.active()==std::size_t(w->value)) stack.entries.clear();
        return state;
    }
    const bool back=op==Routes::back || (w && w->action=="Back");
    const bool forward=op==Routes::forward || (w && w->action=="Forward");
    if (op==Routes::dismiss || (w && w->action=="Close") || (back && !stack.entries.empty())) {
        if (!stack.entries.empty() && (!w || back || stack.active()==std::size_t(w->value))) stack.entries.pop_back();
        return state;
    }
    if (back) {
        if (state.cursor) --state.cursor;
    } else if (forward) {
        if (stack.entries.empty() && state.cursor+1<state.pages.size()) ++state.cursor;
    } else {
        auto page=std::size_t(w ? w->value : Routes::go-op);
        if (page>=p.pages.size()) throw std::invalid_argument("invalid page request");
        stack.entries.clear();
        if (w && w->action=="Reset") {
            state.pages={page};
            state.cursor=0;
        } else if (w && w->action=="Replace") state.pages[state.cursor]=page;
        else if (page!=stack.page) {
            state.pages.resize(state.cursor+1);
            if (state.pages.size()==64) state.pages.erase(state.pages.begin());
            state.cursor=state.pages.size();
            state.pages.push_back(page);
        }
    }
    stack.page=state.pages[state.cursor];
    return state;
}

struct NoticeChange {
    enum Kind { Post, ReadAll, Dismiss, Clear } kind;
    std::string text{};
    Index id=0;
};
Inbox change(Inbox box,const NoticeChange& action,std::size_t limit) {
    switch (action.kind) {
    case NoticeChange::Post:
        if (box.items.size()==limit) box.items.pop_back();
        box.items.insert(box.items.begin(),Notification{action.text,true});
        ++box.serial;
        box.pending=std::min(limit,box.pending+1);
        break;
    case NoticeChange::ReadAll:
        for (auto& item:box.items) item.unread=false;
        break;
    case NoticeChange::Clear:
        box.items.clear();
        box.pending=0;
        break;
    case NoticeChange::Dismiss:
        // A timer, a click and a repeated activation may all target the same
        // toast. Never consume its successor, even if the text is identical.
        if (box.pending && action.id==box.current()) --box.pending;
        break;
    }
    return box;
}
}

void Navigation::build(const Program& p,Column& view,States& values,EventOut<Index> triggers) {
    auto& g=view.graph();
    request=g.events<Index>("fast/nav/request");
    auto inputs=g.merge<Index>("fast/nav/input");
    g.wire(triggers,inputs.left,Policy::Immediate);
    g.wire(*request,inputs.right,Policy::Immediate);
    auto history=g.fold<Index>("fast/nav/history",History{},[&p](const History& h,Index op){
        return navigate(p,h,op);
    });
    g.wire(inputs.out,history.in,p.actionPolicy());
    auto projection=g.map<History,detail::LayerStack>("fast/nav/stack",[](const History& h){ return h.stack; });
    g.wire(history.value,projection.in);
    stack=projection.out;
    auto expose=[&](std::string key,auto read){
        auto node=g.map<History,Index>("fast/nav/state/"+key,read);
        g.wire(history.value,node.in);
        values.emplace(key,node.out);
    };
    if (!p.navigator.empty()) {
        expose(p.navigator,[](const History& h){return h.stack.page;});
        expose(p.navigator+".CanBack",[](const History& h){return h.cursor>0;});
        expose(p.navigator+".CanForward",[](const History& h){return h.cursor+1<h.pages.size();});
    }
    Routes routes{*stack,*request,{},std::vector<std::string>(p.pages.size())};
    std::vector<std::size_t> membership;
    std::vector<std::string> triggersByKey;
    for (const auto& w:p.widgets) {
        membership.push_back(w.layer);
        if (w.kind==Kind::Tab && !w.layer && !p.navigator.empty() && w.selected.state==p.navigator && !w.selected.negate)
            routes.pages.at(w.selected.value)=w.key;
    }
    for (const auto& w:p.wires)
        if (w.type==Wire::Target::Layer || w.type==Wire::Target::Navigation) triggersByKey.push_back(w.source);
    for (const auto& layer:p.layers) {
        routes.layers.push_back({layer.name,layer.anchor.has_value()});
        expose(layer.name+".Open",[id=routes.layers.size()](const History& h){
            return std::ranges::find(h.stack.entries,id,&detail::LayerEntry::id)!=h.stack.entries.end();
        });
    }
    std::move(routes).bind(view,membership,triggersByKey);
}

std::string noticeText(const std::string& prefix,std::string_view caption) {
    if (prefix.size()>noticePrefixBytes) throw std::invalid_argument("notification prefix too long");
    if (caption.empty()) caption="—";
    auto room=noticeBytes-prefix.size();
    if (caption.size()<=room) return std::string(prefix).append(caption);
    // Input is validated, single-line UTF-8. Keep the identifying suffix
    // even for very long labels, without cutting through a scalar.
    constexpr std::string_view dots="…";
    room-=dots.size();
    auto left=room/2;
    while (detail::continuationByte(caption[left])) --left;
    auto right=caption.size()-(room-left);
    while (detail::continuationByte(caption[right])) ++right;
    return std::string(prefix).append(caption.substr(0,left)).append(dots).append(caption.substr(right));
}

void Notifications::build(const Program& p,Column& view,States& values,Captions& labels,EventOut<Index> triggers,
                          std::optional<EventOut<std::string>> captions) {
    auto& g=view.graph();
    const auto prefix="fast/notifications/";
    post=g.events<std::string>("fast/notifications/post");
    expire=g.events<Index>("fast/notifications/expire");
    auto posted=g.filterMap<std::string,NoticeChange>("fast/notifications/received",
        [](const std::string& text){return NoticeChange{NoticeChange::Post,text};});
    auto expired=g.filterMap<Index,NoticeChange>("fast/notifications/timeout",
        [](Index id){return NoticeChange{NoticeChange::Dismiss,{},id};});
    auto action=[&p](Index displayed,Index i) {
        const auto& w=p.wires.at(i);
        if (w.action=="Post") return NoticeChange{NoticeChange::Post,w.message.literal};
        if (w.action=="Dismiss") return NoticeChange{NoticeChange::Dismiss,{},displayed};
        if (w.action=="ReadAll") return NoticeChange{NoticeChange::ReadAll};
        return NoticeChange{NoticeChange::Clear};
    };
    std::vector<std::string> dismiss;
    for (const auto& w:p.wires)
        if (w.type==Wire::Target::Notices && w.action=="Dismiss") dismiss.push_back(w.source);
    std::optional<ValueOut<Index>> displayed;
    auto click=[&]() -> Unary<EventIn<Index>,EventOut<NoticeChange>> {
        const auto name="fast/notifications/action";
        // Preserve graph identities for views without a Dismiss wire.
        if (dismiss.empty())
            return g.filterMap<Index,NoticeChange>(name,[action](Index i){return action(0,i);});
        // Current feeds the next presentation. Feeding it directly back
        // into its own history fold would create a combinational cycle.
        displayed=g.source<Index>("fast/notifications/dismissTarget",0);
        auto gate=g.filterMapWith<Index,Index,NoticeChange>(name,action);
        g.wire(*displayed,gate.left,Policy::Immediate);
        return {gate.right,gate.out};
    }();
    auto host=g.merge<NoticeChange>("fast/notifications/host");
    auto inputs=g.merge<NoticeChange>("fast/notifications/input");
    auto state=g.fold<NoticeChange>("fast/notifications/history",Inbox{},
        [limit=p.capacity](const Inbox& old,const NoticeChange& e){return change(old,e,limit);});
    if (captions) {
        auto messages=g.merge<std::string>("fast/notifications/messages");
        g.wire(*post,messages.left,Policy::Immediate);
        g.wire(*captions,messages.right,Policy::Immediate);
        g.wire(messages.out,posted.in,Policy::Immediate);
    } else g.wire(*post,posted.in,Policy::Immediate);
    g.wire(*expire,expired.in,Policy::Immediate);
    g.wire(triggers,click.in,Policy::Immediate);
    g.wire(posted.out,host.left,Policy::Immediate);
    g.wire(expired.out,host.right,Policy::Immediate);
    g.wire(host.out,inputs.left,Policy::Immediate);
    g.wire(click.out,inputs.right,Policy::Immediate);
    g.wire(inputs.out,state.in,p.actionPolicy());
    inbox=state.value;
    auto number=[&](std::string name,auto fn) {
        auto output=g.map<Inbox,Index>(prefix+name,fn);
        g.wire(*inbox,output.in);
        values.emplace(p.inbox+"."+name,output.out);
        return output.out;
    };
    auto text=[&](std::string name,auto fn) {
        auto output=g.map<Inbox,std::string>(prefix+name,fn);
        g.wire(*inbox,output.in);
        labels.emplace(p.inbox+"."+name,output.out);
    };
    active=number("Current",[](const Inbox& b){return b.current();});
    for (const auto& key:dismiss) detail::ActionKey{*active,*displayed}.bind(view,key);
    number("Showing",[](const Inbox& b){return b.pending!=0;});
    number("Empty",[](const Inbox& b){return b.items.empty();});
    auto unread=[](const Inbox& b){return std::ranges::count(b.items,true,&Notification::unread);};
    number("HasUnread",[unread](const Inbox& b){return unread(b)!=0;});
    text("Unread",[unread](const Inbox& b){return std::to_string(unread(b));});
    text("Message",[](const Inbox& b){return b.pending ? b.items[b.pending-1].text : std::string{};});
    for (std::size_t i=0;i<std::size_t(p.capacity);++i) {
        number("Has"+std::to_string(i),[i](const Inbox& b){return i<b.items.size();});
        text("Item"+std::to_string(i),[i](const Inbox& b){return i<b.items.size()?b.items[i].text:std::string{};});
    }
}

int Notifications::advance(Graph& g,std::uint64_t now,int timeout) {
    if (!active || !timeout) return -1;
    if (now<clock) throw std::invalid_argument("notification clock moved backwards");
    clock=now;
    auto id=g.read(*active);
    if (id!=scheduled) { scheduled=id; started=now; }
    if (!id) return -1;
    auto elapsed=now-started;
    if (elapsed<std::uint64_t(timeout)) return timeout-int(elapsed);
    g.emit(*expire,id);
    scheduled=0;
    return 0;
}
}
