#include "fast_data.hpp"
#include "editor.hpp"
#include "list_hints.hpp"
#include <tessel/model_position.hpp>
#include <variant>

namespace tessel::fast::internal {
struct Selection {
    ListModel model;
    Index key=-1;
    std::optional<std::size_t> offset{};
    bool operator==(const Selection&) const = default;
};

EventOut<Index> ListBinding::guard(Graph& g,const std::string& button,EventOut<Index> request) const {
    // The presentation key is batched. Check against the fold directly:
    // it already includes replacements and earlier valid picks in this batch.
    auto accept=g.filterMapWith<Selection,Index,Index>(button+"/accept",
        [](const Selection& selected,Index shown)->std::optional<Index> {
            if (shown<0 || shown!=selected.key) return {};
            return shown;
        });
    g.wire(current,accept.left,Policy::Immediate);
    g.wire(request,accept.right,Policy::Batched);
    return accept.out;
}

EventOut<std::string> ListBinding::notice(Graph& g,const std::string& name,EventOut<Index> accepted,
                                         const std::string& prefix) const {
    // Let the current activation reach the selection fold before sampling it.
    // A later input in the batch must not rewrite this event's caption.
    auto text=g.filterMapWith<Selection,Index,std::string>(name,
        [prefix](const Selection& selected,Index key)->std::optional<std::string> {
            if (!selected.offset || selected.key!=key) return {};
            return noticeText(prefix,selected.model.at(*selected.offset).label);
        });
    g.wire(current,text.left,Policy::Immediate);
    g.wire(accepted,text.right,Policy::Batched);
    return text.out;
}

namespace {
enum Status : Index { Unbound, Loading, Ready, Failed, Cancelled };

void validate(const ListModel& rows,std::stop_token stop={}) {
    for (std::size_t i=0;i<rows.size();++i) {
        if (stop.stop_requested()) return;
        const auto& label=rows.at(i).label;
        if (label.size()>4096) throw std::invalid_argument("Fast list label exceeds 4096 bytes");
        detail::validateText(label);
    }
}

void count(Graph& g,const std::string& key,ValueOut<ListModel> rows,States& values,Captions& text) {
    auto size=g.map<ListModel,Index>(key+"/count",[](const ListModel& list){return Index(list.size());});
    auto label=g.map<Index,std::string>(key+"/total",[](Index n){return std::to_string(n);});
    g.wire(rows,size.in);
    g.wire(size.out,label.in);
    values.emplace(key+".Count",size.out);
    text.emplace(key+".Count",label.out);
}

struct Choice {
    Index key;
    std::size_t offset;
};
using Change=std::variant<Choice,ListModel>;
Selection select(Selection s,const Change& change) {
    // Reconcile with the entire source. A filter never removes selection.
    if (auto rows=std::get_if<ListModel>(&change)) {
        if (s.offset) {
            auto hint=detail::ListHints::sourceIndex(s.model,*s.offset);
            s.offset=rows->indexOf(std::uint32_t(s.key),hint);
            if (!s.offset) s.key=-1;
        }
        s.model=*rows;
    } else {
        const auto& pick=std::get<Choice>(change);
        s.key=pick.key;
        s.offset=pick.offset;
    }
    return s;
}
}

DataSource DataSource::build(Graph& g,const std::string& id,States& values,Captions& text) {
    auto base="fast/data/"+id+"/";
    auto replace=g.events<ListModel>(base+"replace");
    auto failure=g.events<Unit>(base+"failure");
    auto command=g.events<Index>(base+"command");
    auto snapshot=g.fold<ListModel>(base+"snapshot",ListModel{},
        [](const ListModel&,const ListModel& next){return next;});
    g.wire(replace,snapshot.in,Policy::Immediate);
    count(g,id,snapshot.value,values,text);

    auto ok=g.filterMap<ListModel,Index>(base+"success",[](const ListModel&){return Ready;});
    auto failed=g.filterMap<Unit,Index>(base+"error",[](Unit){return Failed;});
    auto result=g.merge<Index>(base+"result");
    auto actions=g.merge<Index>(base+"actions");
    auto status=g.fold<Index>(base+"state",Index(Unbound),[](Index old,Index next){
        return next==Cancelled && old!=Loading ? old : next;
    });
    g.wire(replace,ok.in,Policy::Immediate);
    g.wire(failure,failed.in,Policy::Immediate);
    g.wire(ok.out,result.left,Policy::Immediate);
    g.wire(failed.out,result.right,Policy::Immediate);
    g.wire(result.out,actions.left,Policy::Immediate);
    g.wire(command,actions.right,Policy::Immediate);
    g.wire(actions.out,status.in,Policy::Immediate);
    auto flag=[&](std::string name,auto test) {
        auto node=g.map<Index,Index>(base+name,test);
        g.wire(status.value,node.in);
        values.emplace(id+"."+name,node.out);
    };
    flag("Bound",[](Index n){return n!=Unbound;});
    flag("Unbound",[](Index n){return n==Unbound;});
    flag("Ready",[](Index n){return n==Ready;});
    flag("Loading",[](Index n){return n==Loading;});
    flag("Failed",[](Index n){return n==Failed;});
    flag("Cancelled",[](Index n){return n==Cancelled;});
    flag("Idle",[](Index n){return n!=Loading;});
    return {replace,failure,command,snapshot.value};
}

void DataSource::set(Graph& g,ListModel items) {
    validate(items);
    g.emit(replace,std::move(items));
    if (worker) worker->request_stop();
    worker.reset();
}
void DataSource::reload(Graph& g) {
    if (!loader) {
        g.emit(failure);
        return;
    }
    // Graph::collect checks the worker's own token even after work returned.
    // The token therefore also identifies the only publishable generation.
    auto next=g.async(g.scope(),replace,failure,[load=loader](std::stop_token stop) {
        if (stop.stop_requested()) return ListModel{};
        auto result=load(stop);
        validate(result,stop);
        return result;
    });
    if (worker) worker->request_stop();
    worker=std::move(next);
    g.emit(command,Index(Loading));
}
void DataSource::cancel(Graph& g) {
    if (!worker) return;
    g.emit(command,Index(Cancelled));
    worker->request_stop();
    worker.reset();
}

ListBinding DataSource::bind(Column& view,const Widget& w,KeyedListPorts list,
                             States& values,Captions& text) const {
    auto& g=view.graph();
    const auto& id=w.key;
    auto visible=rows;
    if (!w.search.empty()) {
        auto query=text.at(w.search);
        auto matches=g.combine<ListModel,std::string,ListModel>(id+"/matches",
            [match=ListMatcher::withHistory()](const ListModel& input,const std::string& filter){
                return match(input,filter);
            });
        g.wire(rows,matches.left);
        g.wire(query,matches.right);
        view.bindSearch(query,list.activate);
        detail::SearchRoutes::watchSource(view,id,rows);
        visible=matches.out;
    }
    auto position=g.mount("@scroll:"+id,ModelPosition{}).ports;
    g.wire(visible,list.items);
    g.wire(visible,position.items);
    g.wire(list.scroll,position.scroll);
    g.wire(position.first,list.first);
    values.emplace(id+".First",position.first);
    values.emplace(id+".Count",position.count);
    auto label=g.map<Index,std::string>(id+"/total",[](Index n){return std::to_string(n);});
    g.wire(position.count,label.in);
    text.emplace(id+".Count",label.out);

    // A ready loader can be collected after a click on the last published
    // viewport. Deliver all replacements before validating any activation.
    auto accept=g.filterMapWith<ListModel,Index,Choice>(id+"/accept",
        [hints=detail::ListHints::bind(view,id)](const ListModel& model,Index key)->std::optional<Choice> {
            if (key<0 || key>UINT32_MAX) return {};
            auto item=std::uint32_t(key);
            if (auto pos=model.indexOf(item,hints->find(item))) return Choice{key,*pos};
            return {};
        });
    g.wire(rows,accept.left,Policy::Immediate);
    g.wire(list.activate,accept.right,Policy::Batched);
    auto update=g.filterMap<ListModel,Change>(id+"/refresh",[](const ListModel& model){return Change{model};});
    auto choose=g.filterMap<Choice,Change>(id+"/choose",[](Choice pick){return Change{pick};});
    auto both=g.merge<Change>(id+"/actions");
    auto selected=g.fold<Change>(id+"/selection",Selection{},select);
    g.wire(replace,update.in,Policy::Immediate);
    g.wire(accept.out,choose.in,Policy::Immediate);
    g.wire(update.out,both.left,Policy::Immediate);
    g.wire(choose.out,both.right,Policy::Immediate);
    g.wire(both.out,selected.in,Policy::Immediate);
    auto key=g.map<Selection,Index>(id+"/key",[](const Selection& s){return s.key;});
    auto caption=g.map<Selection,std::string>(id+"/caption",[](const Selection& s){
        return s.offset ? s.model.at(*s.offset).label : std::string{};
    });
    g.wire(selected.value,key.in);
    g.wire(selected.value,caption.in);
    values.emplace(id+".Key",key.out);
    text.emplace(id+".Selected",caption.out);
    view.bindListSelection(id,key.out);
    auto flag=[&](std::string name,ValueOut<Index> input,auto test) {
        auto node=g.map<Index,Index>(id+"/"+name,test);
        g.wire(input,node.in);
        values.emplace(id+"."+name,node.out);
    };
    flag("HasSelection",key.out,[](Index n){return n>=0;});
    flag("NoSelection",key.out,[](Index n){return n<0;});
    flag("Empty",position.count,[](Index n){return n==0;});
    flag("HasItems",position.count,[](Index n){return n!=0;});
    auto activated=g.filterMap<Choice,Index>(id+"/accepted",[](Choice pick){return pick.key;});
    g.wire(accept.out,activated.in,Policy::Immediate);
    return {activated.out,selected.value};
}
}
