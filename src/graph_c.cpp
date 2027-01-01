#include <tessel/graph.h>
#include <tessel/counter_panel.hpp>
#include <tessel/model_position.hpp>
#include <tessel/paint.hpp>
#include <tessel/recording.hpp>
#include <tessel/search_panel.hpp>
#include "debug_text.hpp"
#include "editor.hpp"
#include "utf8.hpp"
#ifdef CTG_GUI
#include <tessel/native.hpp>
#endif
#include <atomic>
#include <algorithm>
#include <cstdio>
#include <cmath>
#include <unordered_map>
#include <variant>

using namespace tessel;
namespace {
using VI=ValueIn<std::int64_t>;
using VO=ValueOut<std::int64_t>;
using EI=EventIn<Unit>;
using EO=EventOut<Unit>;
using IndexIn=EventIn<int64_t>;
using IndexOut=EventOut<int64_t>;
using TextIn=ValueIn<std::string>;
using TextOut=ValueOut<std::string>;
using InsertIn=EventIn<std::string>;
using InsertOut=EventOut<std::string>;
using ModelIn=ValueIn<ListModel>;
using ModelOut=ValueOut<ListModel>;
using Handle=std::variant<VI,VO,EI,EO,Scope,IndexIn,IndexOut,TextIn,TextOut,InsertIn,InsertOut,ModelIn,ModelOut>;
thread_local char lastError[1024];
std::atomic<std::uint64_t> serial{1};
struct Failure { int code; const char* reason; };
template<class T> T& require(T* p) {
    if (!p) throw Failure{CTG_ARGUMENT,"null argument"};
    return *p;
}
const char* stringArg(const char* text) {
    require(text);
    return text;
}
std::filesystem::path pathArg(const char* path) {
    std::string_view name=stringArg(path);
    bool valid=true;
    for (auto rest=name;valid && !rest.empty();) detail::nextScalar(rest,&valid);
    if (!valid) throw std::invalid_argument("expected UTF-8 path");
    return std::u8string(name.begin(),name.end());
}
std::string_view textView(ctg_bytes bytes) {
    if ((!bytes.data && bytes.size) || bytes.size>INT32_MAX)
        throw Failure{CTG_ARGUMENT,"invalid text buffer"};
    return bytes.size ? std::string_view(bytes.data,bytes.size) : std::string_view{};
}
std::string textArg(ctg_bytes bytes) { return std::string(textView(bytes)); }
ListModel modelArg(const ctg_list_item* items,size_t count) {
    if ((!items && count) || count>UINT32_MAX || count>SIZE_MAX/sizeof(ctg_list_item))
        throw Failure{CTG_ARGUMENT,"invalid list item array"};
    std::vector<ListItem> rows;
    rows.reserve(count);
    for (size_t i=0;i<count;++i) {
        auto label=textArg(items[i].label);
        detail::validateText(label);
        rows.push_back({items[i].key,std::move(label)});
    }
    return ListModel(std::move(rows));
}
bool flag(uint32_t i) {
    if (i>1) throw Failure{CTG_ARGUMENT,"invalid flag"};
    return i!=0;
}
Policy policy(uint32_t i) {
    if (i>CTG_DEFERRED) throw Failure{CTG_ARGUMENT,"invalid wire policy"};
    return Policy(i);
}
template<class F> ctg_status call(F f) noexcept {
    lastError[0]=0;
    auto fail=[](int code,const char* s) {
        std::snprintf(lastError,sizeof lastError,"%s",s);
        return code;
    };
    try { f(); return CTG_OK; }
    catch (Failure e) { return fail(e.code,e.reason); }
    catch (const std::invalid_argument& e) { return fail(CTG_INVALID,e.what()); }
    catch (const std::logic_error& e) { return fail(CTG_STATE,e.what()); }
    catch (const std::exception& e) { return fail(CTG_RUNTIME,e.what()); }
    catch (...) { return fail(CTG_RUNTIME,"unknown runtime error"); }
}
}
struct ctg_recording { std::string data; };
struct ctg_graph {
    Graph graph;
    Column ui{graph,{24,10}};
    std::unordered_map<uint64_t,Handle> handles;
    std::string scratch;
    uint64_t keep(Handle h) {
        auto id=serial.fetch_add(1,std::memory_order_relaxed);
        handles.emplace(id,std::move(h));
        return id;
    }
    template<class T,class H> T get(H h) const {
        auto i=handles.find(h.id);
        if (i==handles.end() || !std::holds_alternative<T>(i->second))
            throw Failure{CTG_HANDLE,"foreign or mismatched handle"};
        return std::get<T>(i->second);
    }
    ctg_bytes bytes(std::string s) {
        scratch=std::move(s);
        return {scratch.data(),scratch.size()};
    }
};

uint32_t ctg_abi_version() { return CTG_ABI_V1; }
const char* ctg_error() { return lastError; }
ctg_status ctg_create(uint32_t abi,ctg_graph** out) {
    return call([&] {
        require(out)=nullptr;
        if (abi!=CTG_ABI_V1) throw Failure{CTG_VERSION,"unsupported graph ABI"};
        *out=new ctg_graph;
    });
}
void ctg_destroy(ctg_graph* g) { delete g; }

namespace {
template<class F> int with(ctg_graph* g,F fn) { return call([&]{ fn(require(g)); }); }
template<class T,class F> int result(ctg_graph* g,T* target,F fn) {
    return with(g,[&](ctg_graph& c){ auto& out=require(target); out=fn(c); });
}
}
ctg_status ctg_source(ctg_graph* g,const char* key,int64_t value,ctg_value_out* out) {
    return result(g,out,[&](auto& c){ return ctg_value_out{c.keep(c.graph.source(stringArg(key),value))}; });
}
ctg_status ctg_events(ctg_graph* g,const char* key,ctg_event_out* out) {
    return result(g,out,[&](auto& c){ return ctg_event_out{c.keep(c.graph.events(stringArg(key)))}; });
}
ctg_status ctg_counter(ctg_graph* g,const char* key,int64_t value,ctg_counter_ports* out) {
    return result(g,out,[&](auto& c){
        auto n=c.graph.counter(stringArg(key),value);
        return ctg_counter_ports{{c.keep(n.inc)},{c.keep(n.value)}};
    });
}
ctg_status ctg_sum(ctg_graph* g,const char* key,ctg_sum_ports* out) {
    return result(g,out,[&](ctg_graph& c){
        auto n=c.graph.combine<int64_t,int64_t,int64_t>(stringArg(key),[](int64_t x,int64_t y){
            if ((y>0 && x>INT64_MAX-y) || (y<0 && x<INT64_MIN-y)) throw std::overflow_error("sum overflow");
            return x+y;
        });
        return ctg_sum_ports{{c.keep(n.left)},{c.keep(n.right)},{c.keep(n.out)}};
    });
}
ctg_status ctg_delay(ctg_graph* g,const char* key,int64_t initial,ctg_delay_ports* out) {
    return result(g,out,[&](auto& c){
        auto n=c.graph.delay(stringArg(key),initial);
        return ctg_delay_ports{{c.keep(n.in)},{c.keep(n.out)}};
    });
}
ctg_status ctg_merge(ctg_graph* g,const char* key,ctg_merge_ports* out) {
    return result(g,out,[&](ctg_graph& c){
        auto n=c.graph.merge<Unit>(stringArg(key));
        return ctg_merge_ports{{c.keep(n.left)},{c.keep(n.right)},{c.keep(n.out)}};
    });
}
ctg_status ctg_number(ctg_graph* g,const char* key,const char* name,ctg_value_in* out) {
    return result(g,out,[&](auto& c){ return ctg_value_in{c.keep(c.ui.number(stringArg(key),stringArg(name)).value)}; });
}
ctg_status ctg_button(ctg_graph* g,const char* key,const char* label,ctg_event_out* out) {
    return result(g,out,[&](auto& c){ return ctg_event_out{c.keep(c.ui.button(stringArg(key),stringArg(label)).activate)}; });
}
ctg_status ctg_panel(ctg_graph* g,const char* key,const char* title,int64_t initial,ctg_panel_ports* out) {
    return result(g,out,[&](auto& c){
        auto n=c.ui.mount(stringArg(key),CounterPanel{stringArg(title),initial});
        return ctg_panel_ports{{c.keep(n.scope)},{c.keep(n.ports.reset)},{c.keep(n.ports.value)}};
    });
}
namespace {
ctg_list_ports listPorts(ctg_graph& c,const char* key,int64_t count,uint32_t height,uint32_t limit,
                         std::function<std::string(int64_t)> label) {
    auto list=c.ui.mount(stringArg(key),[&](Graph& graph,Column& ui) {
        auto ports=ui.virtualList("rows",count,std::move(label),{float(height)},limit);
        return ListPorts{graph.expose(ports.first),graph.expose(ports.scroll),graph.expose(ports.activate)};
    });
    return {{c.keep(list.scope)},{c.keep(list.ports.first)},
            {c.keep(list.ports.scroll)},{c.keep(list.ports.activate)}};
}
ctg_index_ports indexPorts(ctg_graph& c,Fold<int64_t,int64_t> n) {
    return {{c.keep(n.in)},{c.keep(n.value)}};
}
}
ctg_status ctg_indexed_list(ctg_graph* g,const char* key,const char* prefix,int64_t count,
                            uint32_t height,uint32_t limit,ctg_list_ports* out) {
    return result(g,out,[&](ctg_graph& c){
        if (count<0) throw Failure{CTG_ARGUMENT,"negative item count"};
        return listPorts(c,key,count,height,limit,[text=std::string(stringArg(prefix))](int64_t i){
            return text+std::to_string(i);
        });
    });
}
ctg_status ctg_text_list(ctg_graph* g,const char* key,const char* const* labels,size_t count,
                         uint32_t height,uint32_t limit,ctg_list_ports* out) {
    return result(g,out,[&](ctg_graph& c){
        if ((!labels && count) || !std::in_range<int64_t>(count))
            throw Failure{CTG_ARGUMENT,"invalid label array"};
        auto items=std::make_shared<std::vector<std::string>>();
        items->reserve(count);
        for (size_t i=0;i<count;++i) items->emplace_back(stringArg(labels[i]));
        return listPorts(c,key,int64_t(count),height,limit,[items](int64_t i){return (*items)[size_t(i)];});
    });
}
ctg_status ctg_scroll_position(ctg_graph* g,const char* key,int64_t count,ctg_index_ports* out) {
    return result(g,out,[&](ctg_graph& c){
        if (count<0) throw Failure{CTG_ARGUMENT,"negative item count"};
        auto last=count ? count-1 : 0;
        return indexPorts(c,c.graph.fold<int64_t>(stringArg(key),int64_t{0},[last](int64_t pos,int64_t delta){
            return pos+std::clamp(delta,-pos,last-pos);
        }));
    });
}
ctg_status ctg_last_index(ctg_graph* g,const char* key,int64_t initial,ctg_index_ports* out) {
    return result(g,out,[&](ctg_graph& c){
        return indexPorts(c,c.graph.fold<int64_t>(stringArg(key),initial,[](int64_t,int64_t next){return next;}));
    });
}
ctg_status ctg_model_source(ctg_graph* g,const char* key,const ctg_list_item* items,size_t count,ctg_model_out* out) {
    return result(g,out,[&](ctg_graph& c){
        return ctg_model_out{c.keep(c.graph.source(stringArg(key),modelArg(items,count)))};
    });
}
ctg_status ctg_model_lines(ctg_graph* g,const char* key,ctg_bytes text,ctg_model_out* out) {
    return result(g,out,[&](ctg_graph& c){
        auto rows=ListModel::fromLines(textView(text));
        return ctg_model_out{c.keep(c.graph.source(stringArg(key),std::move(rows)))};
    });
}
ctg_status ctg_model_file(ctg_graph* g,const char* key,const char* path,ctg_model_out* out) {
    return result(g,out,[&](ctg_graph& c){
        stringArg(key);
        auto rows=ListModel::fromFile(pathArg(path));
        return ctg_model_out{c.keep(c.graph.source(key,std::move(rows)))};
    });
}
ctg_status ctg_set_model(ctg_graph* g,ctg_model_out h,const ctg_list_item* items,size_t count) {
    return with(g,[&](ctg_graph& c){
        auto source=c.get<ModelOut>(h);
        c.graph.set(source,modelArg(items,count));
    });
}
ctg_status ctg_model_filter(ctg_graph* g,const char* key,ctg_model_filter_ports* out) {
    return result(g,out,[&](ctg_graph& c){
        auto n=c.graph.combine<ListModel,std::string,ListModel>(stringArg(key),ListMatcher::withHistory());
        return ctg_model_filter_ports{{c.keep(n.left)},{c.keep(n.right)},{c.keep(n.out)}};
    });
}
ctg_status ctg_model_position(ctg_graph* g,const char* key,ctg_model_position_ports* out) {
    return result(g,out,[&](ctg_graph& c){
        auto n=c.graph.mount(stringArg(key),ModelPosition{});
        return ctg_model_position_ports{{c.keep(n.scope)},{c.keep(n.ports.items)},{c.keep(n.ports.scroll)},
                                        {c.keep(n.ports.first)},{c.keep(n.ports.count)}};
    });
}
ctg_status ctg_keyed_list(ctg_graph* g,const char* key,uint32_t height,uint32_t limit,ctg_keyed_list_ports* out) {
    return result(g,out,[&](ctg_graph& c){
        auto list=c.ui.mount(stringArg(key),[&](Graph& graph,Column& ui) {
            auto p=ui.keyedList("rows",{float(height)},limit);
            return KeyedListPorts{graph.expose(p.items),graph.expose(p.first),
                                  graph.expose(p.scroll),graph.expose(p.activate)};
        });
        return ctg_keyed_list_ports{{c.keep(list.scope)},{c.keep(list.ports.items)},{c.keep(list.ports.first)},
                                    {c.keep(list.ports.scroll)},{c.keep(list.ports.activate)}};
    });
}
ctg_status ctg_label(ctg_graph* g,const char* key,const char* label) {
    return with(g,[&](auto& c){ c.ui.text(stringArg(key),stringArg(label)); });
}
ctg_status ctg_text_label(ctg_graph* g,const char* key,ctg_text_value_in* out) {
    return result(g,out,[&](ctg_graph& c){
        return ctg_text_value_in{c.keep(c.ui.textLabel(stringArg(key)))};
    });
}
ctg_status ctg_search_panel(ctg_graph* g,const char* key,ctg_search_panel_ports* out) {
    return result(g,out,[&](ctg_graph& c){
        auto panel=c.ui.mount(stringArg(key),SearchPanel{});
        auto& p=panel.ports;
        ctg_keyed_list_ports list{{c.keep(panel.scope)},{c.keep(p.list.items)},{c.keep(p.list.first)},
                                  {c.keep(p.list.scroll)},{c.keep(p.list.activate)}};
        return ctg_search_panel_ports{list,{c.keep(p.source)},{c.keep(p.selected)},
                                      {c.keep(p.summary)},{c.keep(p.selection)}};
    });
}
ctg_status ctg_bind_search(ctg_graph* g,ctg_text_value_out query,ctg_i64_event_out activate) {
    return with(g,[&](ctg_graph& c){ c.ui.bindSearch(c.get<TextOut>(query),c.get<IndexOut>(activate)); });
}
ctg_status ctg_focus_search(ctg_graph* g,uint32_t* accepted) {
    return result(g,accepted,[](ctg_graph& c){ return uint32_t(c.ui.focusSearch()); });
}
ctg_status ctg_text_field(ctg_graph* g,const char* key,const char* label,ctg_bytes initial,ctg_text_field_ports* out) {
    return result(g,out,[&](ctg_graph& c){
        auto field=c.ui.mount(stringArg(key),[&](Graph& graph,Column& ui){
            auto f=ui.textField("field",stringArg(label),textArg(initial));
            return TextField{graph.expose(f.value),graph.expose(f.inserted),graph.expose(f.submit)};
        });
        return ctg_text_field_ports{{c.keep(field.scope)},{c.keep(field.ports.value)},
                                    {c.keep(field.ports.inserted)},{c.keep(field.ports.submit)}};
    });
}
ctg_status ctg_text_length(ctg_graph* g,const char* key,ctg_text_length_ports* out) {
    return result(g,out,[&](ctg_graph& c){
        auto n=c.graph.map<std::string,int64_t>(stringArg(key),detail::validateText);
        return ctg_text_length_ports{{c.keep(n.in)},{c.keep(n.out)}};
    });
}
ctg_status ctg_last_text(ctg_graph* g,const char* key,ctg_last_text_ports* out) {
    return result(g,out,[&](ctg_graph& c){
        auto n=c.graph.fold<std::string>(stringArg(key),std::string{},
            [](const std::string&,const std::string& fragment){return fragment;});
        return ctg_last_text_ports{{c.keep(n.in)},{c.keep(n.value)}};
    });
}
ctg_status ctg_count_text(ctg_graph* g,const char* key,ctg_count_text_ports* out) {
    return result(g,out,[&](ctg_graph& c){
        auto n=c.graph.fold<std::string>(stringArg(key),int64_t{0},[](int64_t n,const std::string&){
            if (n==INT64_MAX) throw std::overflow_error("text event count overflow");
            return n+1;
        });
        return ctg_count_text_ports{{c.keep(n.in)},{c.keep(n.value)}};
    });
}
namespace {
template<class Out,class In,class A,class B>
ctg_status connect(ctg_graph* g,A src,B dst,uint32_t p,uint64_t* id) {
    return with(g,[&](ctg_graph& c){
        auto w=c.graph.wire(c.get<Out>(src),c.get<In>(dst),policy(p));
        if (id) *id=w;
    });
}
}
ctg_status ctg_wire_value(ctg_graph* g,ctg_value_out src,ctg_value_in dst,uint32_t p,uint64_t* id) {
    return connect<VO,VI>(g,src,dst,p,id);
}
ctg_status ctg_wire_event(ctg_graph* g,ctg_event_out src,ctg_event_in dst,uint32_t p,uint64_t* id) {
    return connect<EO,EI>(g,src,dst,p,id);
}
ctg_status ctg_wire_i64_event(ctg_graph* g,ctg_i64_event_out src,ctg_i64_event_in dst,uint32_t p,uint64_t* id) {
    return connect<IndexOut,IndexIn>(g,src,dst,p,id);
}
ctg_status ctg_wire_text_value(ctg_graph* g,ctg_text_value_out src,ctg_text_value_in dst,uint32_t p,uint64_t* id) {
    return connect<TextOut,TextIn>(g,src,dst,p,id);
}
ctg_status ctg_wire_text_event(ctg_graph* g,ctg_text_event_out src,ctg_text_event_in dst,uint32_t p,uint64_t* id) {
    return connect<InsertOut,InsertIn>(g,src,dst,p,id);
}
ctg_status ctg_wire_model(ctg_graph* g,ctg_model_out src,ctg_model_in dst,uint32_t p,uint64_t* id) {
    return connect<ModelOut,ModelIn>(g,src,dst,p,id);
}
ctg_status ctg_validate(ctg_graph* g) { return with(g,[](auto& c){ c.graph.validate(); }); }
ctg_status ctg_set(ctg_graph* g,ctg_value_out h,int64_t v) {
    return with(g,[&](ctg_graph& c){ c.graph.set(c.get<VO>(h),v); });
}
ctg_status ctg_emit(ctg_graph* g,ctg_event_out h) {
    return with(g,[&](ctg_graph& c){ c.graph.emit(c.get<EO>(h)); });
}
ctg_status ctg_read(ctg_graph* g,ctg_value_out h,int64_t* out) {
    return result(g,out,[&](ctg_graph& c){ return c.graph.read(c.get<VO>(h)); });
}
ctg_status ctg_read_text(ctg_graph* g,ctg_text_value_out h,ctg_bytes* out) {
    return result(g,out,[&](ctg_graph& c){ return c.bytes(c.graph.read(c.get<TextOut>(h))); });
}
ctg_status ctg_read_model_size(ctg_graph* g,ctg_model_out h,size_t* out) {
    return result(g,out,[&](ctg_graph& c){return c.graph.read(c.get<ModelOut>(h)).size();});
}
ctg_status ctg_read_model_item(ctg_graph* g,ctg_model_out h,size_t index,ctg_list_item* out) {
    return result(g,out,[&](ctg_graph& c){
        auto rows=c.graph.read(c.get<ModelOut>(h));
        if (index>=rows.size()) throw Failure{CTG_ARGUMENT,"model index out of range"};
        auto& item=rows.at(index);
        return ctg_list_item{item.key,c.bytes(item.label)};
    });
}
ctg_status ctg_tick(ctg_graph* g) { return with(g,[](auto& c){ c.graph.tick(); }); }
ctg_status ctg_get_state(ctg_graph* g,ctg_state* out) {
    return result(g,out,[](auto& c){ return ctg_state{c.graph.frame(),c.graph.revision(),c.graph.pending(),0}; });
}
ctg_status ctg_needs_update(ctg_graph* g,uint32_t* out) {
    return result(g,out,[](auto& c){ return uint32_t(c.ui.pending()); });
}
ctg_status ctg_edit_text(ctg_graph* g,uint32_t k,ctg_bytes text,int32_t start,int32_t length,
                         uint32_t flags,uint32_t* accepted) {
    return result(g,accepted,[&](ctg_graph& c){
        static_assert(CTG_EDIT_UNDO==int(EditKind::Undo) && CTG_EDIT_REDO==int(EditKind::Redo));
        static_assert(CTG_EDIT_SEGMENT_LEFT==int(EditKind::SegmentLeft) &&
                      CTG_EDIT_SEGMENT_RIGHT==int(EditKind::SegmentRight));
        if (k>CTG_EDIT_SEGMENT_RIGHT || flags>CTG_SHIFT ||
            !detail::validEdit(EditKind(k),text.size!=0,start,length,bool(flags&CTG_SHIFT)))
            throw Failure{CTG_ARGUMENT,"invalid edit arguments"};
        TextEdit edit{EditKind(k),textArg(text),start,length,bool(flags&CTG_SHIFT)};
        if (!c.ui.focusedField()) {
            detail::validateText(edit.text);
            return uint32_t{0};
        }
        return uint32_t(c.ui.editText(std::move(edit)));
    });
}
ctg_status ctg_route(ctg_graph* g,uint32_t k,float x,float y,uint32_t flags) {
    return with(g,[&](auto& c){
        if (k==uint32_t(InputKind::Scroll) || k>CTG_LIST_END || flags>3 || !std::isfinite(x) || !std::isfinite(y))
            throw Failure{CTG_ARGUMENT,"invalid input"};
        c.ui.route({InputKind(k),x,y,bool(flags&CTG_SHIFT),bool(flags&CTG_REPEAT)});
    });
}
ctg_status ctg_scroll(ctg_graph* g,float x,float y,int32_t lines) {
    return with(g,[&](auto& c){
        if (!std::isfinite(x) || !std::isfinite(y)) throw Failure{CTG_ARGUMENT,"invalid scroll coordinates"};
        c.ui.route({InputKind::Scroll,x,y,false,false,lines});
    });
}
ctg_status ctg_invoke(ctg_graph* g,const char* key) {
    return with(g,[&](auto& c){
        if (!c.ui.invoke(stringArg(key))) throw Failure{CTG_INVALID,"not an actionable row"};
    });
}
ctg_status ctg_update(ctg_graph* g,int32_t w,int32_t h) {
    return with(g,[&](auto& c){ c.ui.update(w,h,"SVG"); });
}
ctg_status ctg_unmount(ctg_graph* g,ctg_scope h) {
    return with(g,[&](ctg_graph& c){ c.ui.edit([&]{ c.graph.unmount(c.get<Scope>(h)); }); });
}
ctg_status ctg_push_focus(ctg_graph* g,ctg_scope h) {
    return with(g,[&](ctg_graph& c){ c.ui.pushFocus(c.get<Scope>(h)); });
}
ctg_status ctg_pop_focus(ctg_graph* g) { return with(g,[](auto& c){ c.ui.popFocus(); }); }
ctg_status ctg_rewire(ctg_graph* g,uint64_t rev,uint64_t w,const char* path,uint32_t p,uint32_t dry,uint64_t* out) {
    return result(g,out,[&](auto& c){
        if (w>SIZE_MAX) throw Failure{CTG_ARGUMENT,"wire out of range"};
        return c.graph.rewire(rev,w,stringArg(path),policy(p),flag(dry));
    });
}
ctg_status ctg_inspect(ctg_graph* g,uint32_t values,ctg_bytes* out) {
    return result(g,out,[&](auto& c){ return c.bytes(c.ui.inspect(flag(values))); });
}
ctg_status ctg_svg(ctg_graph* g,ctg_bytes* out) {
    return result(g,out,[](auto& c){ return c.bytes(svg(c.ui.snapshot())); });
}
ctg_status ctg_record(ctg_graph* g,uint32_t payloads) {
    return with(g,[&](auto& c){ c.ui.record(flag(payloads)); });
}
ctg_status ctg_stop(ctg_graph* g,ctg_bytes* out) {
    return result(g,out,[](auto& c){ return c.bytes(c.graph.stopRecording()); });
}
ctg_status ctg_load_recording(ctg_graph* g,const char* path,ctg_bytes* out) {
    return result(g,out,[&](auto& c){ return c.bytes(loadRecording(pathArg(path))); });
}
ctg_status ctg_open_recording(const char* path,ctg_recording** owner,ctg_bytes* out) {
    return call([&]{
        require(owner)=nullptr;
        require(out)={};
        auto file=std::make_unique<ctg_recording>();
        file->data=loadRecording(pathArg(path));
        *out={file->data.data(),file->data.size()};
        *owner=file.release();
    });
}
void ctg_close_recording(ctg_recording* owner) { delete owner; }
ctg_status ctg_save_new_recording(const char* path,ctg_bytes tape) {
    return call([&]{
        if (!tape.data && tape.size) throw Failure{CTG_ARGUMENT,"null recording buffer"};
        if (tape.size>detail::maxTapeSize) throw detail::RecordingLimit(detail::maxTapeSize);
        saveNewRecording(pathArg(path),{tape.data ? tape.data : "",tape.size});
    });
}
ctg_status ctg_replay(ctg_graph* g,const char* data,size_t n) {
    return with(g,[&](auto& c){
        if (!data || n>detail::maxTapeSize) throw Failure{CTG_ARGUMENT,"invalid recording"};
        c.ui.replayBytes({data,n});
    });
}
ctg_status ctg_run(ctg_graph* g,const char* title,int32_t w,int32_t h,const char* font) {
#ifdef CTG_GUI
    return with(g,[&](auto& c){ run(stringArg(title),w,h,stringArg(font),c.ui); });
#else
    (void)g; (void)title; (void)w; (void)h; (void)font;
    return call([]{ throw Failure{CTG_UNAVAILABLE,"compiled without native GUI"}; });
#endif
}
