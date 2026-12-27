#pragma once
#include "graph.hpp"
#include "tessel.h"

namespace tessel {
enum class InputKind { Move, Down, Up, Leave, Blur, Tab, Enter, Space, Cancel };
struct Input {
    InputKind kind;
    float x = 0, y = 0;
    bool shift = false, repeat = false;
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
enum class Role { Text, Number, Button };
struct RowSnapshot {
    std::string key, name, text;
    Role role;
    ct_rect bounds;
    int pixels;
    std::uint32_t color;
    bool hovered, pressed, focused;
    std::uint64_t id = 0;
    bool enabled = true;
    bool canInvoke() const { return enabled && role == Role::Button && bounds.w > 0 && bounds.h > 0; }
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
    void bindHeight(const std::string& key, ValueOut<float>);
    void route(Input);
    bool invoke(const std::string& key);
    bool captured() const;
    bool pending() const;
    const Snapshot& update(int width, int height, std::string backend = {});
    const Snapshot& snapshot() const;
    std::string inspect(bool values = false) const;
    void record(bool payloads = false);
    void replay(const std::string& tape) { graph().replay(tape,this); }
};
}
