#pragma once
#include "graph.hpp"
#include "tessel.h"
#include <filesystem>
#include <span>
#include <string_view>

namespace tessel {
enum class InputKind {
    Move, Down, Up, Leave, Blur, Tab, Enter, Space, Cancel, Scroll,
    ArrowUp, ArrowDown, PageUp, PageDown, ListHome, ListEnd, Back, Forward
};
struct Input {
    InputKind kind;
    float x = 0, y = 0;
    bool shift = false, repeat = false;
    int lines = 0; // Scroll only, positive towards later items
};
struct ColumnStyle {
    float padding = 16, gap = 8;
};
struct RowStyle {
    float height = 32;
    int pixels = 16;
    std::uint32_t color = 0x142e31;
    float before = 0;
};
struct Button { EventOut<Unit> activate; };
struct Number { ValueIn<std::int64_t> value; };
enum class EditKind {
    Insert, Backspace, DeleteForward, Left, Right, Home, End, SelectAll, Place, Compose,
    Undo=16, Redo,
    // Resolve against this batch's field contents and emit an ordinary Place.
    SegmentLeft=24, SegmentRight
};
struct TextEdit {
    EditKind kind;
    std::string text{};
    int start = -1, length = 0; // Unicode scalar offsets, -1 for unspecified IME position
    bool extend = false;
};
struct TextField {
    ValueOut<std::string> value; // committed text only
    EventOut<std::string> inserted;
    EventOut<Unit> submit;
};
enum class ClipboardAction { Copy, Cut, Paste };
// A synchronous text-only backend. Return empty/false on failure.
// Implementations must not re-enter the column or its graph.
struct TextClipboard {
    static constexpr std::size_t pasteLimit = 1024 * 1024; // resulting UTF-8 bytes
    virtual ~TextClipboard() = default;
    virtual std::string readText() = 0;
    virtual bool writeText(const std::string&) = 0;
};
struct TextView {
    int anchor = 0, caret = 0;
    std::string preedit{};
    int start = 0, length = 0;
    bool operator==(const TextView&) const = default;
};
struct ListPorts {
    ValueIn<std::int64_t> first;
    EventOut<std::int64_t> scroll, activate; // relative lines, absolute item index
};
struct ListItem {
    std::uint32_t key;
    std::string label;
    bool operator==(const ListItem&) const = default;
};
namespace detail { struct ListHints; struct ListGesture; struct ActionKey; }
// An immutable value. Copies share the data. Filtering keeps just the selected
// offsets into the original storage, even when applied to an existing filter.
class ListModel {
    friend class Graph;
    friend class ListMatcher;
    friend struct detail::ListHints;
    friend struct detail::ListGesture;
    std::shared_ptr<const std::vector<ListItem>> data;
    std::shared_ptr<const std::vector<std::uint32_t>> order;
    // Two filtered slices of the same data may have different rows.
    std::shared_ptr<const void> identity() const {
        if (order) return order;
        return data;
    }
public:
    ListModel() = default;
    explicit ListModel(std::vector<ListItem>);
    // LF or CRLF, optional UTF-8 BOM. Keys are one-based source line numbers.
    static ListModel fromLines(std::string_view text);
    // Read a stable regular file (up to INT32_MAX bytes) without a whole-file buffer.
    static ListModel fromFile(const std::filesystem::path& path);
    // Cancellation interrupts either pass between blocks.
    static ListModel fromFile(const std::filesystem::path& path, std::stop_token);
    std::size_t size() const { return order ? order->size() : data ? data->size() : 0; }
    // Total rows in the shared backing store, including non-matches.
    std::size_t retainedRows() const { return data ? data->size() : 0; }
    const ListItem& at(std::size_t i) const;
    // Display index in this snapshot, including any active filter. A known
    // source position can speed up sparse keys and is always checked first.
    std::optional<std::size_t> indexOf(std::uint32_t key,
        std::optional<std::size_t> sourceIndex = {}) const;
    bool operator==(const ListModel&) const;
    ListModel matching(std::string_view query) const;
    template<class Predicate> ListModel filter(Predicate keep) const {
        // Pin the input while calling user code. Defer building an index until
        // the first rejection, without invoking the predicate a second time.
        const auto input=*this;
        const auto n=input.size();
        auto index=[&](std::size_t i){ return input.order ? (*input.order)[i] : std::uint32_t(i); };
        std::size_t first=0;
        while (first<n && keep((*input.data)[index(first)])) ++first;
        if (first==n) return input;
        std::vector<std::uint32_t> indices;
        // A long prefix followed by one more hit should not double the capacity.
        indices.reserve(first>n/2 ? n-1 : first);
        for (std::size_t i=0;i<first;++i) indices.push_back(index(i));
        for (auto i=first+1;i<n;++i) {
            auto offset=index(i);
            if (keep((*input.data)[offset])) indices.push_back(offset);
        }
        if (indices.empty()) return {};
        ListModel result;
        result.data=input.data;
        result.order=std::make_shared<const std::vector<std::uint32_t>>(std::move(indices));
        return result;
    }
};
// One matcher per search node, used on the graph's single writer thread.
// The default keeps only a weak hint. Neither mode owns the source rows.
class ListMatcher {
    using Indices=std::vector<std::uint32_t>;
    struct Hint {
        std::weak_ptr<const Indices> indices;
        std::string query;
        bool empty=false;
    };
    struct Entry {
        std::shared_ptr<const Indices> indices; // null for all or no matches
        std::string query;
        bool empty;
        std::size_t bytes() const {
            return query.size()+(indices ? indices->capacity()*sizeof(std::uint32_t) : 0);
        }
    };
    std::size_t budget=0;
    mutable std::weak_ptr<const void> source;
    mutable Hint hint;
    mutable std::vector<Entry> recent;
    mutable std::size_t scanned=0;
public:
    // Retain up to eight recent queries. Charge query bytes and the reserved
    // capacity of each index. An empty query or a different input clears them.
    static ListMatcher withHistory(std::size_t maxBytes=4*1024*1024) {
        ListMatcher matcher;
        matcher.budget=maxBytes;
        return matcher;
    }
    ListModel operator()(const ListModel& input,std::string_view query) const;
    std::size_t examined() const { return scanned; }
    std::size_t historyBytes() const;
};
struct KeyedListPorts {
    ValueIn<ListModel> items;
    ValueIn<std::int64_t> first; // position in the current model
    EventOut<std::int64_t> scroll, activate; // relative lines, stable item key
};
struct Painter;
namespace detail { struct Drawing; struct TextDrag; struct LayerRoutes; struct SearchRoutes; struct SelectionButton; }
enum class Role { Text, Number, Button, TextField };
struct ListPosition {
    std::int64_t index, count; // zero-based display position in the current result set
    bool operator==(const ListPosition&) const = default;
};
struct RowSnapshot {
    std::string key, name, text;
    Role role;
    ct_rect bounds;
    int pixels;
    std::uint32_t color;
    bool hovered, pressed, focused;
    std::uint64_t id = 0;
    bool enabled = true;
    std::shared_ptr<const detail::Drawing> drawing{};
    std::optional<TextView> editor{};
    std::optional<ListPosition> position{};
    // Absent on ordinary rows. Focus changes never update this bound value.
    std::optional<bool> selected{};
    bool canInvoke() const { return enabled && role == Role::Button && bounds.w > 0 && bounds.h > 0; }
    bool canFocus() const { return canInvoke() || (enabled && role==Role::TextField && bounds.w>0 && bounds.h>0); }
};
using RowPaint = std::function<void(Painter&, const RowSnapshot&)>;
using Arrange = std::function<void(int width, int height, std::span<ct_rect>)>;
struct ViewStats {
    std::size_t layoutPasses = 0, painted = 0, reused = 0, generated = 0;
};
struct Snapshot {
    int width, height;
    std::uint64_t frame;
    std::vector<RowSnapshot> rows; // reading, painting and Tab order
};

class Box;
// One window, one layout pass. Graph must outlive its column.
// Route against the last published snapshot, then commit once per input batch.
class Column {
    friend class Graph;
    friend struct detail::TextDrag;
    friend struct detail::LayerRoutes;
    friend struct detail::SearchRoutes;
    friend struct detail::SelectionButton;
    friend struct detail::ActionKey;
    friend struct detail::ListHints;
    friend struct detail::ListGesture;
    friend struct SearchPanel;
    // Recover the structure of a formatted label from its existing inputs.
    // This may only decorate the row's text: equal text reuses its drawing.
    void setLabelPaint(const std::string&,std::function<RowPaint()>);
    template<class A,class B,class F>
    void setLabelPaint(const std::string& key,ValueIn<A> a,ValueIn<B> b,F prepare) {
        setLabelPaint(key,[this,a,b,prepare] {
            return prepare(std::any_cast<const A&>(graph().internalRead(a.erase())),
                           std::any_cast<const B&>(graph().internalRead(b.erase())));
        });
    }
    const Snapshot& display(int, int, std::string);
    struct State;
    std::unique_ptr<State> state;
    void writeRows(detail::JsonOutput&, bool values) const;
    void noteView() const;
    void withRows(const std::function<void()>&);
    void synchronize() const;
public:
    explicit Column(Graph&, ColumnStyle = {});
    ~Column();
    template<class Factory> auto mount(std::string key, Factory factory) {
        using Result = Instance<std::invoke_result_t<Factory,Graph&,Column&>>;
        std::optional<Result> instance;
        withRows([&] {
            instance.emplace(graph().mount(std::move(key),[&](Graph& g){ return factory(g,*this); }));
        });
        return std::move(*instance);
    }
    Graph& graph() const;
    void edit(const std::function<void()>&);
    void pushFocus(Scope);
    void popFocus();
    bool invoke(std::uint64_t id);
    bool focus(std::uint64_t id);
    void text(std::string key, std::string label, RowStyle = {});
    ValueIn<std::string> textLabel(std::string key, RowStyle = {});
    void backend(std::string key, RowStyle = {});
    Number number(std::string key, std::string name = "计数", RowStyle = {64,40});
    Button button(std::string key, std::string label, RowStyle = {48,16});
    TextField textField(std::string key, std::string label, std::string initial = {}, RowStyle = {42,16});
    // A standalone search field opts in to focusSearch without a virtual list.
    TextField searchBox(std::string key, std::string label, std::string initial = {}, RowStyle = {42,16});
    // Explicit keyboard routing only. The filter and selection still use wires.
    void bindSearch(ValueOut<std::string> query, EventOut<std::int64_t> activate);
    // Focus the associated field and select its text, if the shortcut is available.
    bool focusSearch();
    // Routed to the current keyboard focus. Composition is transient and never inserts text.
    bool editText(TextEdit);
    // Resolve the selection including earlier input in this batch. Only the
    // resulting edits enter the graph and recording, never the clipboard I/O.
    // A focused list row supports Copy of its full, nonempty label only.
    bool clipboard(ClipboardAction, TextClipboard&);
    const RowSnapshot* focusedField() const;
    // One layout box, stable index-based identities, only visible labels are materialized.
    ListPorts virtualList(std::string key, std::int64_t count,
        std::function<std::string(std::int64_t)> label, RowStyle = {}, std::size_t maxRows = 0);
    KeyedListPorts keyedList(std::string key, RowStyle = {}, std::size_t maxRows = 0);
    // The placeholder is shared by painting and accessibility. Model labels stay unchanged.
    KeyedListPorts keyedList(std::string key, RowStyle, std::size_t maxRows, std::string emptyLabel);
    void setLayout(Arrange);
    // Opt-in named layout. See <tessel/boxes.hpp>. Bind after adding the rows.
    void setBoxes(Box);
    void setPaint(const std::string& key, RowPaint);
    ViewStats stats() const;
    // Keep the visible button caption and accessible name in sync.
    void bindLabel(const std::string& key, ValueOut<std::string> source);
    void bindSelected(const std::string& key, ValueOut<bool> source);
    // Each visible keyed row gets an independent selected flag. A negative
    // key clears selection. Binding a keyed list's height sets its viewport,
    // leaving its fixed row pitch intact.
    void bindListSelection(const std::string& key, ValueOut<std::int64_t> selectedKey);
    void bindHeight(const std::string& key, ValueOut<float>);
    void route(Input);
    bool invoke(const std::string& key);
    bool captured() const;
    // True until the next required view update, including the initial layout.
    bool pending() const;
    const Snapshot& update(int width, int height, std::string backend = {});
    const Snapshot& snapshot() const;
    std::string inspect(bool values = false) const;
    void record(bool payloads = false);
    void replay(const std::string& tape) { graph().replay(tape,this); }
    void replayBytes(std::string_view tape) { graph().replayBytes(tape,this); }
};
}
