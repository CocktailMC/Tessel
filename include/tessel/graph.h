#ifndef TESSEL_GRAPH_H
#define TESSEL_GRAPH_H
#include <stdint.h>
#include <stddef.h>
#if defined(_WIN32)
# if defined(CTG_BUILD)
#  define CTG_API __declspec(dllexport)
# else
#  define CTG_API __declspec(dllimport)
# endif
#else
# define CTG_API __attribute__((visibility("default")))
#endif
#ifdef __cplusplus
extern "C" {
#endif

// v1. Frozen C layouts, fixed-width discriminants. Single owner thread per graph.
// Keys and captions are copied, NUL-terminated UTF-8. A graph owns its nodes,
// slots and returned bytes. Independent recordings have their own lifetime.
#define CTG_ABI_V1 UINT32_C(0x00010000)
typedef struct ctg_graph ctg_graph;
typedef struct ctg_recording ctg_recording;
typedef int32_t ctg_status;
enum { CTG_OK=0, CTG_ARGUMENT=1, CTG_VERSION=2, CTG_HANDLE=3, CTG_INVALID=4,
       CTG_STATE=5, CTG_RUNTIME=6, CTG_UNAVAILABLE=7 };
enum { CTG_IMMEDIATE=0, CTG_BATCHED=1, CTG_DEFERRED=2 };
enum { CTG_UNIT_V1=1, CTG_I64_V1=2, CTG_UTF8_V1=3, CTG_MODEL_V1=4 };
// Down/Up are pointer buttons. Wheel input (kind 9 in recordings) uses ctg_scroll.
enum { CTG_MOVE=0, CTG_DOWN, CTG_UP, CTG_LEAVE, CTG_BLUR, CTG_TAB, CTG_ENTER, CTG_SPACE, CTG_CANCEL,
       CTG_ARROW_UP=10, CTG_ARROW_DOWN, CTG_PAGE_UP, CTG_PAGE_DOWN, CTG_LIST_HOME, CTG_LIST_END };
enum { CTG_SHIFT=1, CTG_REPEAT=2 };
typedef struct { uint64_t id; } ctg_value_in;   // i64 v1
typedef struct { uint64_t id; } ctg_value_out;
typedef struct { uint64_t id; } ctg_event_in;   // unit v1
typedef struct { uint64_t id; } ctg_event_out;
typedef struct { uint64_t id; } ctg_scope;
typedef struct { ctg_event_in inc; ctg_value_out value; } ctg_counter_ports;
typedef struct { ctg_scope scope; ctg_event_in reset; ctg_value_out value; } ctg_panel_ports;
typedef struct { ctg_value_in left,right; ctg_value_out out; } ctg_sum_ports;
typedef struct { ctg_value_in in; ctg_value_out out; } ctg_delay_ports;
typedef struct { ctg_event_in left,right; ctg_event_out out; } ctg_merge_ports;
typedef struct { const char *data; size_t size; } ctg_bytes;
typedef struct { uint64_t frame,revision; uint32_t pending,reserved; } ctg_state;

// Additive list API. An index event is neither an i64 value nor a Unit event.
typedef struct { uint64_t id; } ctg_i64_event_in;
typedef struct { uint64_t id; } ctg_i64_event_out;
typedef struct {
    ctg_scope scope;
    ctg_value_in first;
    ctg_i64_event_out scroll,activate;
} ctg_list_ports;
typedef struct { ctg_i64_event_in in; ctg_value_out value; } ctg_index_ports;

// Single-line UTF-8. Committed values and individual insertion events have
// distinct handles. Edit kinds are used only with ctg_edit_text.
enum { CTG_EDIT_INSERT=0, CTG_EDIT_BACKSPACE, CTG_EDIT_DELETE_FORWARD,
       CTG_EDIT_LEFT, CTG_EDIT_RIGHT, CTG_EDIT_HOME, CTG_EDIT_END,
       CTG_EDIT_SELECT_ALL, CTG_EDIT_PLACE, CTG_EDIT_COMPOSE,
       CTG_EDIT_UNDO=16, CTG_EDIT_REDO,
       CTG_EDIT_SEGMENT_LEFT=24, CTG_EDIT_SEGMENT_RIGHT };
typedef struct { uint64_t id; } ctg_text_value_in;
typedef struct { uint64_t id; } ctg_text_value_out;
typedef struct { uint64_t id; } ctg_text_event_in;
typedef struct { uint64_t id; } ctg_text_event_out;
typedef struct {
    ctg_scope scope;
    ctg_text_value_out value;
    ctg_text_event_out inserted;
    ctg_event_out submit;
} ctg_text_field_ports;
typedef struct { ctg_text_value_in in; ctg_value_out out; } ctg_text_length_ports;
typedef struct { ctg_text_event_in in; ctg_text_value_out value; } ctg_last_text_ports;
typedef struct { ctg_text_event_in in; ctg_value_out value; } ctg_count_text_ports;

// Immutable snapshots of ordered rows. Keys are unique across a single model.
typedef struct { uint32_t key; ctg_bytes label; } ctg_list_item;
typedef struct { uint64_t id; } ctg_model_in;
typedef struct { uint64_t id; } ctg_model_out;
typedef struct { ctg_model_in items; ctg_text_value_in query; ctg_model_out out; } ctg_model_filter_ports;
typedef struct {
    ctg_scope scope;
    ctg_model_in items;
    ctg_i64_event_in scroll;
    ctg_value_out first,count;
} ctg_model_position_ports;
typedef struct {
    ctg_scope scope;
    ctg_model_in items;
    ctg_value_in first;
    ctg_i64_event_out scroll,activate;
} ctg_keyed_list_ports;
typedef struct {
    ctg_keyed_list_ports list;
    ctg_model_in source;
    ctg_value_in selected;
    ctg_text_value_out summary,selection;
} ctg_search_panel_ports;

CTG_API uint32_t ctg_abi_version(void);
// Error string is thread-local, valid until the next status-returning call.
CTG_API const char *ctg_error(void);
CTG_API ctg_status ctg_create(uint32_t abi,ctg_graph **out);
CTG_API void ctg_destroy(ctg_graph *g);
CTG_API ctg_status ctg_source(ctg_graph*,const char*,int64_t,ctg_value_out*);
CTG_API ctg_status ctg_events(ctg_graph*,const char*,ctg_event_out*);
CTG_API ctg_status ctg_counter(ctg_graph*,const char*,int64_t,ctg_counter_ports*);
CTG_API ctg_status ctg_sum(ctg_graph*,const char*,ctg_sum_ports*);
CTG_API ctg_status ctg_delay(ctg_graph*,const char*,int64_t,ctg_delay_ports*);
CTG_API ctg_status ctg_merge(ctg_graph*,const char*,ctg_merge_ports*);
CTG_API ctg_status ctg_number(ctg_graph*,const char*,const char*,ctg_value_in*);
CTG_API ctg_status ctg_button(ctg_graph*,const char*,const char*,ctg_event_out*);
CTG_API ctg_status ctg_panel(ctg_graph*,const char*,const char*,int64_t,ctg_panel_ports*);
// Rows are keyed as "<key>/rows/<zero-based index>". max_rows=0 fills the viewport.
// Indexed labels are generated lazily as prefix + decimal index. Text labels are copied.
CTG_API ctg_status ctg_indexed_list(ctg_graph*,const char* key,const char* prefix,int64_t count,
                                    uint32_t row_height,uint32_t max_rows,ctg_list_ports*);
CTG_API ctg_status ctg_text_list(ctg_graph*,const char* key,const char* const* labels,size_t count,
                                 uint32_t row_height,uint32_t max_rows,ctg_list_ports*);
CTG_API ctg_status ctg_scroll_position(ctg_graph*,const char* key,int64_t count,ctg_index_ports*);
CTG_API ctg_status ctg_last_index(ctg_graph*,const char* key,int64_t initial,ctg_index_ports*);
// Copies single-line UTF-8 labels. NULL items is valid only when count is zero.
CTG_API ctg_status ctg_model_source(ctg_graph*,const char* key,const ctg_list_item*,size_t count,ctg_model_out*);
// Create a source from up to INT32_MAX bytes of UTF-8 (optional BOM, LF or CRLF).
// Lines are copied, including empty ones. Keys start at 1. A final LF ends the last line.
CTG_API ctg_status ctg_model_lines(ctg_graph*,const char* key,ctg_bytes text,ctg_model_out*);
// Same snapshot from a regular file. Keep it stable until return. path is UTF-8.
// CTG_INVALID for malformed data or oversize files, CTG_RUNTIME for I/O errors.
CTG_API ctg_status ctg_model_file(ctg_graph*,const char* key,const char* path,ctg_model_out*);
CTG_API ctg_status ctg_set_model(ctg_graph*,ctg_model_out,const ctg_list_item*,size_t count);
CTG_API ctg_status ctg_model_filter(ctg_graph*,const char* key,ctg_model_filter_ports*);
// first resets to zero when the ordered model changes, even at equal size.
CTG_API ctg_status ctg_model_position(ctg_graph*,const char* key,ctg_model_position_ports*);
// first is a display index. activate carries a stable key, also used in "<key>/rows/<item key>".
CTG_API ctg_status ctg_keyed_list(ctg_graph*,const char* key,uint32_t row_height,uint32_t max_rows,ctg_keyed_list_ports*);
// Chinese search results. Wire the original model to source, the filtered
// model to list.items and a stable key (negative for none) to selected.
CTG_API ctg_status ctg_search_panel(ctg_graph*,const char* key,ctg_search_panel_ports*);
// Before the first update, associate a field's value and a list's activate
// output for keyboard navigation. Filtering still needs its own wires.
CTG_API ctg_status ctg_bind_search(ctg_graph*,ctg_text_value_out query,ctg_i64_event_out activate);
// Focus the matching query and select all text. accepted is 0 if unavailable.
CTG_API ctg_status ctg_focus_search(ctg_graph*,uint32_t* accepted);
CTG_API ctg_status ctg_label(ctg_graph*,const char* key,const char* label);
// Read-only label. Its accessible name follows the connected text value.
CTG_API ctg_status ctg_text_label(ctg_graph*,const char* key,ctg_text_value_in*);
// Field row key is "<key>/field". Initial and edit bytes are copied by size,
// without a terminator. NULL data is allowed only for an empty string.
CTG_API ctg_status ctg_text_field(ctg_graph*,const char* key,const char* label,
                                  ctg_bytes initial,ctg_text_field_ports*);
CTG_API ctg_status ctg_text_length(ctg_graph*,const char* key,ctg_text_length_ports*);
CTG_API ctg_status ctg_last_text(ctg_graph*,const char* key,ctg_last_text_ports*);
CTG_API ctg_status ctg_count_text(ctg_graph*,const char* key,ctg_count_text_ports*);
// Wire serials are local to this graph. Output serial pointer may be NULL.
CTG_API ctg_status ctg_wire_value(ctg_graph*,ctg_value_out,ctg_value_in,uint32_t policy,uint64_t*);
CTG_API ctg_status ctg_wire_event(ctg_graph*,ctg_event_out,ctg_event_in,uint32_t policy,uint64_t*);
CTG_API ctg_status ctg_wire_i64_event(ctg_graph*,ctg_i64_event_out,ctg_i64_event_in,uint32_t policy,uint64_t*);
CTG_API ctg_status ctg_wire_text_value(ctg_graph*,ctg_text_value_out,ctg_text_value_in,uint32_t policy,uint64_t*);
CTG_API ctg_status ctg_wire_text_event(ctg_graph*,ctg_text_event_out,ctg_text_event_in,uint32_t policy,uint64_t*);
CTG_API ctg_status ctg_wire_model(ctg_graph*,ctg_model_out,ctg_model_in,uint32_t policy,uint64_t*);
CTG_API ctg_status ctg_validate(ctg_graph*);
CTG_API ctg_status ctg_set(ctg_graph*,ctg_value_out,int64_t);
CTG_API ctg_status ctg_emit(ctg_graph*,ctg_event_out);
CTG_API ctg_status ctg_read(ctg_graph*,ctg_value_out,int64_t*);
CTG_API ctg_status ctg_read_model_size(ctg_graph*,ctg_model_out,size_t*);
CTG_API ctg_status ctg_tick(ctg_graph*);
CTG_API ctg_status ctg_get_state(ctg_graph*,ctg_state*);
// Includes view-only work such as focus and IME updates. Drain with ctg_update.
CTG_API ctg_status ctg_needs_update(ctg_graph*,uint32_t*);
CTG_API ctg_status ctg_route(ctg_graph*,uint32_t kind,float x,float y,uint32_t flags);
// Targets keyboard focus. start/length are scalar offsets for composition
// (-1 start means end), Place uses start, CTG_SHIFT extends a selection.
// Undo/Redo use empty text, start -1 or 0, length 0 and flags 0. A focused
// field consumes the command even when there is no change to restore.
// Segment movements take empty text, start -1 or 0, length 0 and optional
// CTG_SHIFT. The resolved scalar offset is recorded as CTG_EDIT_PLACE.
// On success *accepted is 0 if the focused editor did not consume this edit.
CTG_API ctg_status ctg_edit_text(ctg_graph*,uint32_t kind,ctg_bytes text,int32_t start,
                                 int32_t length,uint32_t flags,uint32_t* accepted);
// Hit-test the last published viewport. Positive lines move towards later rows.
CTG_API ctg_status ctg_scroll(ctg_graph*,float x,float y,int32_t lines);
CTG_API ctg_status ctg_invoke(ctg_graph*,const char* key);
CTG_API ctg_status ctg_update(ctg_graph*,int32_t width,int32_t height);
CTG_API ctg_status ctg_unmount(ctg_graph*,ctg_scope);
CTG_API ctg_status ctg_push_focus(ctg_graph*,ctg_scope);
CTG_API ctg_status ctg_pop_focus(ctg_graph*);
// Replaces a wire's source by public endpoint path. Preview never publishes.
CTG_API ctg_status ctg_rewire(ctg_graph*,uint64_t revision,uint64_t wire,const char* source,
                             uint32_t policy,uint32_t preview,uint64_t* result);
// Bytes remain valid until the next bytes-producing call or graph destruction.
CTG_API ctg_status ctg_read_model_item(ctg_graph*,ctg_model_out,size_t index,ctg_list_item*);
CTG_API ctg_status ctg_read_text(ctg_graph*,ctg_text_value_out,ctg_bytes*);
CTG_API ctg_status ctg_inspect(ctg_graph*,uint32_t include_values,ctg_bytes*);
CTG_API ctg_status ctg_svg(ctg_graph*,ctg_bytes*);
// Once started, oversized payloads do not interrupt input or updates.
// ctg_stop then ends recording and returns CTG_INVALID without a partial tape.
CTG_API ctg_status ctg_record(ctg_graph*,uint32_t include_payloads);
CTG_API ctg_status ctg_stop(ctg_graph*,ctg_bytes*);
// Binary I/O only (1 byte to 64 MiB). UTF-8 paths. Replay validates the contents.
// Loaded bytes belong to the graph. Saving never overwrites an existing path.
CTG_API ctg_status ctg_load_recording(ctg_graph*,const char* path,ctg_bytes*);
CTG_API ctg_status ctg_save_new_recording(const char* path,ctg_bytes tape);
// Independent immutable storage, valid across graph calls until closed.
// On success close *owner exactly once. Do not free the borrowed bytes.
CTG_API ctg_status ctg_open_recording(const char* path,ctg_recording** owner,ctg_bytes*);
CTG_API void ctg_close_recording(ctg_recording*);
// Synchronously borrows data[0..size). Keep it stable until return.
CTG_API ctg_status ctg_replay(ctg_graph*,const char*,size_t);
CTG_API ctg_status ctg_run(ctg_graph*,const char* title,int32_t width,int32_t height,const char* font);
#ifdef __cplusplus
}
#endif
#endif
