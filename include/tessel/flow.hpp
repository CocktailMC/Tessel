#pragma once
#include "graph.h"
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace tessel::flow {
struct ListItem {
    uint32_t key;
    std::string label;
    bool operator==(const ListItem&) const = default;
};
struct Error : std::runtime_error {
    ctg_status status;
    explicit Error(ctg_status code) : std::runtime_error(ctg_error()), status(code) {}
};
enum class Policy : uint32_t { Immediate=CTG_IMMEDIATE, Batched=CTG_BATCHED, Deferred=CTG_DEFERRED };
enum class Edit : uint32_t {
    Insert=CTG_EDIT_INSERT, Backspace=CTG_EDIT_BACKSPACE, DeleteForward=CTG_EDIT_DELETE_FORWARD,
    Left=CTG_EDIT_LEFT, Right=CTG_EDIT_RIGHT, Home=CTG_EDIT_HOME, End=CTG_EDIT_END,
    SelectAll=CTG_EDIT_SELECT_ALL, Place=CTG_EDIT_PLACE, Compose=CTG_EDIT_COMPOSE,
    Undo=CTG_EDIT_UNDO, Redo=CTG_EDIT_REDO,
    SegmentLeft=CTG_EDIT_SEGMENT_LEFT, SegmentRight=CTG_EDIT_SEGMENT_RIGHT
};

// File bytes stay valid across graph calls. Moving transfers ownership.
class Recording {
    std::unique_ptr<ctg_recording,decltype(&ctg_close_recording)> owner{nullptr,ctg_close_recording};
    ctg_bytes data{};
public:
    explicit Recording(const char* path) {
        ctg_recording* raw=nullptr;
        if (auto rc=ctg_open_recording(path,&raw,&data)) throw Error(rc);
        owner.reset(raw);
    }
    std::string_view bytes() const & {
        return owner ? std::string_view(data.data,data.size) : std::string_view{};
    }
    std::string_view bytes() const && = delete;
};

// RAII facade over the versioned C ABI. No C++ runtime objects cross the DLL.
class Graph {
    std::unique_ptr<ctg_graph,decltype(&ctg_destroy)> g{nullptr,ctg_destroy};
    static void check(ctg_status rc) { if (rc) throw Error(rc); }
    template<class T,class F,class... A> T get(F f,A... args) const {
        T out{};
        check(f(g.get(),args...,&out));
        return out;
    }
    static std::string copy(ctg_bytes b) { return {b.data,b.size}; }
    static std::vector<ctg_list_item> borrow(std::span<const ListItem> rows) {
        std::vector<ctg_list_item> items;
        items.reserve(rows.size());
        for (auto& row:rows) items.push_back({row.key,{row.label.data(),row.label.size()}});
        return items;
    }
public:
    Graph() {
        ctg_graph* raw=nullptr;
        check(ctg_create(CTG_ABI_V1,&raw));
        g.reset(raw);
    }
    auto source(const char* key,int64_t initial) { return get<ctg_value_out>(ctg_source,key,initial); }
    auto events(const char* key) { return get<ctg_event_out>(ctg_events,key); }
    auto counter(const char* key,int64_t initial=0) { return get<ctg_counter_ports>(ctg_counter,key,initial); }
    auto sum(const char* key) { return get<ctg_sum_ports>(ctg_sum,key); }
    auto delay(const char* key,int64_t initial) { return get<ctg_delay_ports>(ctg_delay,key,initial); }
    auto merge(const char* key) { return get<ctg_merge_ports>(ctg_merge,key); }
    auto panel(const char* key,const char* title,int64_t initial=0) {
        return get<ctg_panel_ports>(ctg_panel,key,title,initial);
    }
    auto indexedList(const char* key,const char* prefix,int64_t count,uint32_t height=32,uint32_t limit=0) {
        return get<ctg_list_ports>(ctg_indexed_list,key,prefix,count,height,limit);
    }
    auto textList(const char* key,std::span<const char* const> labels,uint32_t height=32,uint32_t limit=0) {
        return get<ctg_list_ports>(ctg_text_list,key,labels.data(),labels.size(),height,limit);
    }
    auto scrollPosition(const char* key,int64_t count) {
        return get<ctg_index_ports>(ctg_scroll_position,key,count);
    }
    auto lastIndex(const char* key,int64_t initial=-1) {
        return get<ctg_index_ports>(ctg_last_index,key,initial);
    }
    auto modelSource(const char* key,std::span<const ListItem> initial={}) {
        auto items=borrow(initial);
        return get<ctg_model_out>(ctg_model_source,key,items.data(),items.size());
    }
    auto modelLines(const char* key,std::string_view text) {
        return get<ctg_model_out>(ctg_model_lines,key,ctg_bytes{text.data(),text.size()});
    }
    auto modelFile(const char* key,const char* path) {
        return get<ctg_model_out>(ctg_model_file,key,path);
    }
    auto modelFilter(const char* key) { return get<ctg_model_filter_ports>(ctg_model_filter,key); }
    auto modelPosition(const char* key) { return get<ctg_model_position_ports>(ctg_model_position,key); }
    auto keyedList(const char* key,uint32_t height=32,uint32_t limit=0) {
        return get<ctg_keyed_list_ports>(ctg_keyed_list,key,height,limit);
    }
    auto searchPanel(const char* key) { return get<ctg_search_panel_ports>(ctg_search_panel,key); }
    void bindSearch(ctg_text_value_out query,ctg_i64_event_out activate) {
        check(ctg_bind_search(g.get(),query,activate));
    }
    bool focusSearch() { return get<uint32_t>(ctg_focus_search)!=0; }
    void label(const char* key,const char* title) { check(ctg_label(g.get(),key,title)); }
    auto textLabel(const char* key) { return get<ctg_text_value_in>(ctg_text_label,key); }
    auto textField(const char* key,const char* title,std::string_view initial={}) {
        return get<ctg_text_field_ports>(ctg_text_field,key,title,ctg_bytes{initial.data(),initial.size()});
    }
    auto textLength(const char* key) { return get<ctg_text_length_ports>(ctg_text_length,key); }
    auto lastText(const char* key) { return get<ctg_last_text_ports>(ctg_last_text,key); }
    auto countText(const char* key) { return get<ctg_count_text_ports>(ctg_count_text,key); }
    auto button(const char* key,const char* title) { return get<ctg_event_out>(ctg_button,key,title); }
    auto number(const char* key,const char* name) { return get<ctg_value_in>(ctg_number,key,name); }
    uint64_t wire(ctg_event_out a,ctg_event_in b,Policy p=Policy::Batched) {
        return get<uint64_t>(ctg_wire_event,a,b,uint32_t(p));
    }
    uint64_t wire(ctg_i64_event_out a,ctg_i64_event_in b,Policy p=Policy::Batched) {
        return get<uint64_t>(ctg_wire_i64_event,a,b,uint32_t(p));
    }
    uint64_t wire(ctg_value_out a,ctg_value_in b,Policy p=Policy::Batched) {
        return get<uint64_t>(ctg_wire_value,a,b,uint32_t(p));
    }
    uint64_t wire(ctg_text_value_out a,ctg_text_value_in b,Policy p=Policy::Batched) {
        return get<uint64_t>(ctg_wire_text_value,a,b,uint32_t(p));
    }
    uint64_t wire(ctg_text_event_out a,ctg_text_event_in b,Policy p=Policy::Batched) {
        return get<uint64_t>(ctg_wire_text_event,a,b,uint32_t(p));
    }
    uint64_t wire(ctg_model_out a,ctg_model_in b,Policy p=Policy::Batched) {
        return get<uint64_t>(ctg_wire_model,a,b,uint32_t(p));
    }
    void validate() { check(ctg_validate(g.get())); }
    void set(ctg_value_out v,int64_t n) { check(ctg_set(g.get(),v,n)); }
    void set(ctg_model_out v,std::span<const ListItem> rows) {
        auto items=borrow(rows);
        check(ctg_set_model(g.get(),v,items.data(),items.size()));
    }
    void emit(ctg_event_out e) { check(ctg_emit(g.get(),e)); }
    int64_t read(ctg_value_out v) const { return get<int64_t>(ctg_read,v); }
    std::string read(ctg_text_value_out v) const { return copy(get<ctg_bytes>(ctg_read_text,v)); }
    size_t modelSize(ctg_model_out v) const { return get<size_t>(ctg_read_model_size,v); }
    ListItem modelItem(ctg_model_out v,size_t index) const {
        auto item=get<ctg_list_item>(ctg_read_model_item,v,index);
        return {item.key,copy(item.label)};
    }
    ctg_state state() const { return get<ctg_state>(ctg_get_state); }
    bool needsUpdate() const { return get<uint32_t>(ctg_needs_update)!=0; }
    void tick() { check(ctg_tick(g.get())); }
    void update(int w,int h) { check(ctg_update(g.get(),w,h)); }
    void invoke(const char* key) { check(ctg_invoke(g.get(),key)); }
    void route(uint32_t kind,float x=0,float y=0,uint32_t flags=0) { check(ctg_route(g.get(),kind,x,y,flags)); }
    bool editText(Edit kind,std::string_view text={},int32_t start=-1,int32_t length=0,bool extend=false) {
        return get<uint32_t>(ctg_edit_text,uint32_t(kind),ctg_bytes{text.data(),text.size()},
                             start,length,uint32_t(extend))!=0;
    }
    void scroll(float x,float y,int32_t lines) { check(ctg_scroll(g.get(),x,y,lines)); }
    void unmount(ctg_scope s) { check(ctg_unmount(g.get(),s)); }
    void pushFocus(ctg_scope s) { check(ctg_push_focus(g.get(),s)); }
    void popFocus() { check(ctg_pop_focus(g.get())); }
    uint64_t rewire(uint64_t revision,uint64_t id,const char* path,Policy p,bool preview=false) {
        return get<uint64_t>(ctg_rewire,revision,id,path,uint32_t(p),uint32_t(preview));
    }
    std::string inspect(bool values=false) const { return copy(get<ctg_bytes>(ctg_inspect,uint32_t(values))); }
    std::string svg() const { return copy(get<ctg_bytes>(ctg_svg)); }
    void record(bool payloads=false) { check(ctg_record(g.get(),payloads)); }
    std::string stop() { return copy(get<ctg_bytes>(ctg_stop)); }
    // Stop first, then save the graph's bytes before another call can replace
    // them. Use stop() instead if a failed save needs to be retried.
    void stopToNewFile(const char* path) {
        check(ctg_save_new_recording(path,get<ctg_bytes>(ctg_stop)));
    }
    std::string loadRecording(const char* path) { return copy(get<ctg_bytes>(ctg_load_recording,path)); }
    static void saveNewRecording(const char* path,std::string_view tape) {
        check(ctg_save_new_recording(path,{tape.data(),tape.size()}));
    }
    void replayBytes(std::string_view tape) { check(ctg_replay(g.get(),tape.data(),tape.size())); }
    void replay(const std::string& tape) { replayBytes(tape); }
    void replayFile(const char* path) {
        Recording file(path);
        replayBytes(file.bytes());
    }
    void run(const char* title,int w,int h,const char* font) { check(ctg_run(g.get(),title,w,h,font)); }
};
}
