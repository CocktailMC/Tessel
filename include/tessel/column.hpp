#pragma once
#include "graph.hpp"
#include "tessel.h"
#include <span>
#include <string_view>

namespace tessel {
enum class InputKind {
    Move, Down, Up, Leave, Blur, Tab, Enter, Space, Cancel, Scroll,
    ArrowUp, ArrowDown, PageUp, PageDown, ListHome, ListEnd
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
enum class EditKind { Insert, Backspace, DeleteForward, Left, Right, Home, End, SelectAll, Place, Compose };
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
// An immutable value. Copies share the data. Filtering keeps just the selected
// offsets into the original storage, even when applied to an existing filter.
class ListModel {
    std::shared_ptr<const std::vector<ListItem>> data;
    std::shared_ptr<const std::vector<std::uint32_t>> order;
public:
    ListModel() = default;
    explicit ListModel(std::vector<ListItem>);
    // LF or CRLF, optional UTF-8 BOM. Keys are one-based source line numbers.
    static ListModel fromLines(std::string_view text);
    std::size_t size() const { return order ? order->size() : data ? data->size() : 0; }
    const ListItem& at(std::size_t i) const;
    bool operator==(const ListModel&) const;
    ListModel matching(std::string_view query) const {
        if (query.empty()) return *this;
        return filter([query](const ListItem& item){return item.label.find(query)!=std::string::npos;});
    }
    template<class Predicate> ListModel filter(Predicate keep) const {
        auto indices = std::make_shared<std::vector<std::uint32_t>>();
        for (std::size_t i=0; i<size(); ++i)
            if (keep(at(i))) indices->push_back(order ? (*order)[i] : std::uint32_t(i));
        if (indices->size()==size()) return *this;
        ListModel result;
        result.data = data;
        result.order = std::move(indices);
        return result;
    }
};
struct KeyedListPorts {
    ValueIn<ListModel> items;
    ValueIn<std::int64_t> first; // position in the current model
    EventOut<std::int64_t> scroll, activate; // relative lines, stable item key
};
struct Painter;
namespace detail { struct Drawing; }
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

// One window, one vertical layout pass. Graph must outlive its column.
// Route against the last published snapshot, then commit once per input batch.
class Column {
    friend class Graph;
    const Snapshot& display(int, int, std::string);
    struct State;
    std::unique_ptr<State> state;
    std::string rowsJson(bool values) const;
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
    void backend(std::string key, RowStyle = {});
    Number number(std::string key, std::string name = "计数", RowStyle = {64,40});
    Button button(std::string key, std::string label, RowStyle = {48,16});
    TextField textField(std::string key, std::string label, std::string initial = {}, RowStyle = {42,16});
    // Routed to the current keyboard focus. Composition is transient and never inserts text.
    bool editText(TextEdit);
    const RowSnapshot* focusedField() const;
    // One layout box, stable index-based identities, only visible labels are materialized.
    ListPorts virtualList(std::string key, std::int64_t count,
        std::function<std::string(std::int64_t)> label, RowStyle = {}, std::size_t maxRows = 0);
    KeyedListPorts keyedList(std::string key, RowStyle = {}, std::size_t maxRows = 0);
    void setLayout(Arrange);
    void setPaint(const std::string& key, RowPaint);
    ViewStats stats() const;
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
};
}
