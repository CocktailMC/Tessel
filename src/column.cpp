#include <tessel/column.hpp>
#include <algorithm>
#include "debug_text.hpp"
#include <cmath>

namespace tessel {
namespace {
enum class Action { Press, ReleaseInside, ReleaseOutside, Keyboard, Invoke, Cancel };
bool dimension(float x) { return std::isfinite(x) && x >= 0 && x < 1e7f; }
bool contains(ct_rect r, float x, float y) {
    if (x < r.x || x >= r.x+r.w || y < r.y || y >= r.y+r.h) return false;
    float radius = std::min({9.f, r.w/2, r.h/2});
    float dx = std::max(0.f, std::abs(x-r.x-r.w/2) - (r.w/2-radius));
    float dy = std::max(0.f, std::abs(y-r.y-r.h/2) - (r.h/2-radius));
    return dx*dx + dy*dy <= radius*radius;
}
}

struct Column::State {
    struct Row {
        std::string key, name;
        RowStyle style;
        Role role;
        bool backend = false;
        std::optional<ValueOut<std::string>> formatted;
        std::optional<EventOut<Action>> route;
        std::optional<ValueOut<float>> height;
        Scope scope;
        std::uint64_t id;
    };
    Graph& graph;
    ColumnStyle style;
    std::vector<Row> rows;
    Snapshot view{};
    using Target = std::optional<std::size_t>;
    Target focus, capture;
    struct Domain { Scope scope; std::optional<std::uint64_t> restore; };
    std::vector<Domain> domains;
    std::uint64_t revision = 0, nextId = 1;
    bool allowed(std::size_t i) const {
        return domains.empty() || graph.within(rows[i].scope,domains.back().scope);
    }
    void refreshDomain(std::optional<std::uint64_t> restore = {}) {
        focus.reset();
        if (capture && !allowed(*capture)) cancel();
        for (std::size_t i=0;i<view.rows.size();++i) {
            auto& item = view.rows[i];
            item.enabled = allowed(i);
            if (item.id == restore && item.canInvoke()) focus = i;
        }
        if (!focus) tab(false);
        interactionDirty = true;
    }
    float x = -1, y = -1;
    bool initialized = false, interactionDirty = false, editing = false;
    std::string backendName;

    State(Graph& g, ColumnStyle s) : graph(g), style(s) {
        if (!dimension(s.padding) || !dimension(s.gap)) throw std::invalid_argument("invalid column style");
    }
    void check(const std::string& key, RowStyle s) const {
        if (graph.editing() != editing || (initialized && !editing)) throw std::logic_error("column already initialized");
        if (key.empty() || std::ranges::any_of(rows, [&](auto& r){ return r.key == graph.qualify(key) && graph.alive(r.scope); }))
            throw std::invalid_argument("empty or duplicate row key: " + key);
        if (!dimension(s.height) || !dimension(s.before) || s.pixels < 1 || s.pixels > 256)
            throw std::invalid_argument("invalid row style: " + key);
    }
    Target hit() const {
        for (auto i = view.rows.size(); i > 0; --i) {
            auto& row = view.rows[i-1];
            if (row.canInvoke() && contains(row.bounds,x,y)) return i-1;
        }
        return {};
    }
    void send(std::size_t id, Action a) { graph.internalSend(rows[id].route->erase(), a); }
    void cancel() {
        if (capture) send(*capture, Action::Cancel);
        capture.reset();
    }
    void tab(bool reverse) {
        auto n = view.rows.size();
        for (std::size_t step=0; step<n; ++step) {
            auto i = reverse ? (focus.value_or(n)+n-1-step)%n : (focus ? *focus+1+step : step)%n;
            if (view.rows[i].canInvoke()) { focus = i; return; }
        }
        focus.reset();
    }
};

Column::Column(Graph& g, ColumnStyle style) : state(std::make_unique<State>(g,style)) {}
Column::~Column() = default;
void Column::text(std::string key, std::string label, RowStyle style) {
    state->check(key,style);
    state->rows.push_back({state->graph.qualify(key), std::move(label), style, Role::Text, false, {}, {}, {},state->graph.scope(),state->nextId++});
}
void Column::backend(std::string key, RowStyle style) {
    text(std::move(key), {}, style);
    state->rows.back().backend = true;
}
Number Column::number(std::string key, std::string name, RowStyle style) {
    state->check(key,style);
    auto node = state->graph.map<std::int64_t,std::string>(key, [](auto n){ return std::to_string(n); });
    state->rows.push_back({state->graph.qualify(key), std::move(name), style, Role::Number, false, node.out, {}, {},state->graph.scope(),state->nextId++});
    return {node.in};
}
Button Column::button(std::string key, std::string label, RowStyle style) {
    state->check(key,style);
    auto& g = state->graph;
    auto route = g.events<Action>(key + "/route");
    auto recognize = g.filterMap<Action,Unit>(key, [](Action action) -> std::optional<Unit> {
        if (action == Action::ReleaseInside || action == Action::Keyboard || action == Action::Invoke)
            return Unit{};
        return {};
    });
    g.wire(route, recognize.in, Policy::Immediate);
    state->rows.push_back({state->graph.qualify(key), std::move(label), style, Role::Button, false, {}, route, {},g.scope(),state->nextId++});
    return {recognize.out};
}
void Column::bindHeight(const std::string& key, ValueOut<float> source) {
    auto& s = *state;
    if (s.graph.editing() != s.editing || (s.initialized && !s.editing)) throw std::logic_error("column already initialized");
    for (auto& row : s.rows) if (row.key == s.graph.qualify(key) && s.graph.alive(row.scope)) {
        if (row.height) throw std::invalid_argument("height already bound");
        auto h = s.graph.map<float,float>(key + "/height", [](float v) {
            if (!dimension(v)) throw std::invalid_argument("invalid row height");
            return v;
        });
        s.graph.wire(source,h.in);
        row.height = h.out;
        return;
    }
    throw std::invalid_argument("unknown row: " + key);
}
Graph& Column::graph() const { return state->graph; }
void Column::withRows(const std::function<void()>& build) {
    auto saved = std::make_unique<State>(*state);
    try { build(); }
    catch (...) { state = std::move(saved); throw; }
}
void Column::edit(const std::function<void()>& changes) {
    withRows([&]{
        state->editing = true;
        graph().edit(changes);
        state->editing = false;
    });
    synchronize();
}
void Column::synchronize() const {
    auto& s = *state;
    if (s.graph.editing()) throw std::logic_error("input during graph edit");
    if (s.revision == s.graph.revision()) return;
    s.revision = s.graph.revision();
    s.interactionDirty = true;
    // Retain surviving targets by identity, even when earlier siblings are removed.
    auto remap = [&](State::Target& target) {
        if (!target) return;
        if (!s.graph.alive(s.rows[*target].scope)) { target.reset(); return; }
        *target -= std::count_if(s.rows.begin(),s.rows.begin()+*target,
            [&](auto& r){ return !s.graph.alive(r.scope); });
    };
    auto lost = s.focus && !s.graph.alive(s.rows[*s.focus].scope);
    std::size_t survivingBefore = 0;
    if (lost) survivingBefore = std::count_if(s.rows.begin(),s.rows.begin()+*s.focus,
        [&](auto& r){ return s.graph.alive(r.scope); });
    remap(s.focus);
    remap(s.capture);
    std::size_t pos = 0;
    std::erase_if(s.view.rows,[&](auto&){ return !s.graph.alive(s.rows[pos++].scope); });
    std::erase_if(s.rows,[&](auto& row){ return !s.graph.alive(row.scope); });
    bool popped = false;
    std::optional<std::uint64_t> restore;
    while (!s.domains.empty() && !s.graph.alive(s.domains.back().scope)) {
        restore = s.domains.back().restore;
        s.domains.pop_back();
        popped = true;
    }
    if (popped) s.refreshDomain(restore);
    else if (lost && !s.view.rows.empty()) {
        s.focus = (survivingBefore + s.view.rows.size()-1)%s.view.rows.size();
        s.tab(false);
    }
}
void Column::pushFocus(Scope owner) {
    synchronize();
    auto& s = *state;
    if (!s.graph.alive(owner) || (!s.domains.empty() && !s.graph.within(owner,s.domains.back().scope)))
        throw std::invalid_argument("invalid focus domain");
    std::optional<std::uint64_t> restore;
    if (s.focus) restore = s.rows[*s.focus].id;
    s.domains.push_back({owner,restore});
    if (graph().recording()) graph().note("push "+std::to_string(owner.generation()));
    s.refreshDomain();
}
void Column::popFocus() {
    synchronize();
    auto& s = *state;
    if (s.domains.empty()) throw std::logic_error("empty focus stack");
    if (graph().recording()) graph().note("pop");
    auto restore = s.domains.back().restore;
    s.domains.pop_back();
    s.refreshDomain(restore);
}
bool Column::focus(std::uint64_t id) {
    synchronize();
    auto& s = *state;
    for (std::size_t i=0;i<s.view.rows.size();++i)
        if (s.view.rows[i].id == id && s.view.rows[i].canInvoke()) {
            if (graph().recording()) graph().note("focus "+std::to_string(id));
            s.focus = i;
            s.interactionDirty = true;
            return true;
        }
    return false;
}
void Column::route(Input in) {
    synchronize();
    auto& s = *state;
    if (!s.initialized) throw std::logic_error("route requires initial snapshot");
    s.interactionDirty = true;
    if (graph().recording()) {
        auto line = detail::output();
        line<<"route "<<int(in.kind)<<' '<<in.x<<' '<<in.y<<' '<<in.shift<<' '<<in.repeat;
        graph().note(line.str());
    }
    using enum InputKind;
    switch (in.kind) {
    case Move: case Down: case Up:
        s.x = in.x;
        s.y = in.y;
        if (in.kind == Down && !s.capture) {
            s.focus = s.capture = s.hit();
            if (s.capture) s.send(*s.capture, Action::Press);
        } else if (in.kind == Up && s.capture) {
            s.send(*s.capture, s.hit() == s.capture ? Action::ReleaseInside : Action::ReleaseOutside);
            s.capture.reset();
        }
        break;
    case Blur:
        s.cancel();
        s.focus.reset();
        [[fallthrough]];
    case Leave: s.x = s.y = -1; break;
    case Cancel: s.cancel(); break;
    case Tab: if (!in.repeat) s.tab(in.shift); break;
    case Enter: case Space:
        if (s.focus && !in.repeat) s.send(*s.focus, Action::Keyboard);
        break;
    }
}
bool Column::invoke(std::uint64_t id) {
    synchronize();
    for (auto& row : state->view.rows) if (row.id == id) return invoke(row.key);
    return false;
}
bool Column::invoke(const std::string& key) {
    synchronize();
    for (std::size_t i=0; i<state->view.rows.size(); ++i) {
        auto& row = state->view.rows[i];
        if (row.key == key && row.canInvoke()) {
            state->send(i,Action::Invoke);
            if (graph().recording()) graph().note("invoke "+std::to_string(row.id));
            return true;
        }
    }
    return false;
}
bool Column::captured() const { synchronize(); return state->capture.has_value(); }
bool Column::pending() const { synchronize(); return state->interactionDirty || state->graph.pending(); }
const Snapshot& Column::snapshot() const { synchronize(); return state->view; }

const Snapshot& Column::update(int width, int height, std::string backend) {
    synchronize();
    if (width < 0 || height < 0) throw std::invalid_argument("negative viewport");
    graph().validate();
    if (graph().pending()) graph().tick();
    const auto& view = display(width,height,std::move(backend));
    if (graph().recording()) noteView();
    return view;
}
const Snapshot& Column::display(int width,int height,std::string backend) {
    synchronize();
    auto& s = *state;
    // An exposure can replay the published snapshot without layout or graph reads.
    if (s.initialized && !s.interactionDirty && s.view.width == width && s.view.height == height &&
        s.view.frame == s.graph.frame() && s.backendName == backend) return s.view;
    Snapshot next{width,height,s.graph.frame(),{}};
    next.rows.reserve(s.rows.size());
    const float pad = s.style.padding;
    const float w = std::max(0.f,width-2*pad);
    float y = pad;
    for (auto& r : s.rows) {
        y += r.style.before;
        float h = r.height ? std::any_cast<float>(s.graph.internalRead(r.height->erase())) : r.style.height;
        ct_rect rect{pad,y,w,std::clamp(height-y,0.f,h)};
        auto text = r.formatted ? std::any_cast<std::string>(s.graph.internalRead(r.formatted->erase())) : r.backend ? backend : r.name;
        auto i = next.rows.size();
        bool active = s.allowed(i) && r.role == Role::Button && rect.w > 0 && rect.h > 0;
        if (!active && s.focus == i) s.focus.reset();
        if (!active && s.capture == i) s.cancel();
        next.rows.push_back({r.key, r.backend ? backend : r.name, std::move(text), r.role, rect,
            r.style.pixels, r.style.color, active && contains(rect,s.x,s.y), s.capture == i, s.focus == i,r.id,s.allowed(i)});
        y += h + s.style.gap;
    }
    s.view = std::move(next);
    s.backendName = std::move(backend);
    s.initialized = true;
    s.interactionDirty = false;
    return s.view;
}

void Column::noteView() const {
    auto& v = snapshot();
    graph().note("view "+std::to_string(v.width)+" "+std::to_string(v.height)+" "+
                 detail::field(state->backendName)+" "+detail::field(rowsJson(true)));
}
void Column::record(bool payloads) {
    if (state->capture || state->focus || !state->domains.empty() || state->interactionDirty)
        throw std::logic_error("start recording before interaction");
    graph().record(payloads);
    if (state->initialized) noteView();
}
std::string Column::inspect(bool values) const {
    auto json = graph().inspect(values);
    json.pop_back();
    return json + rowsJson(values);
}
std::string Column::rowsJson(bool values) const {
    using detail::quote;
    auto& view = snapshot();
    auto out = detail::output();
    out << ",\"width\":" << view.width << ",\"height\":" << view.height << ",\"rows\":[";
    bool first=true;
    for (auto& row:view.rows) {
        if (!first) out<<',';
        first=false;
        auto b=row.bounds;
        out << "{\"key\":" << quote(row.key) << ",\"id\":" << row.id << ",\"role\":" << int(row.role)
            << ",\"bounds\":[" << b.x << ',' << b.y << ',' << b.w << ',' << b.h << ']'
            << ",\"focus\":" << int(row.focused) << ",\"invoke\":" << int(row.canInvoke());
        if (values) out << ",\"text\":" << quote(row.text);
        out << '}';
    }
    out << "]}";
    return out.str();
}
}
