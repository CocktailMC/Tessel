#include <tessel/column.hpp>
#include <algorithm>
#include "debug_text.hpp"
#include "drawing.hpp"
#include "editor.hpp"
#include <cmath>
#include <map>
#include <unordered_map>
#include <unordered_set>

namespace tessel {
namespace {
constexpr auto keyRange = std::uint64_t{1} << 32;
enum class Action { Press, ReleaseInside, ReleaseOutside, Keyboard, Invoke, Cancel };
bool dimension(float x) { return std::isfinite(x) && x >= 0 && x < 1e7f; }
bool sameVisual(const RowSnapshot& a, const RowSnapshot& b) {
    auto x = a.bounds, y = b.bounds;
    return x.x==y.x && x.y==y.y && x.w==y.w && x.h==y.h && a.text==b.text &&
           a.name==b.name && a.pixels==b.pixels && a.color==b.color && a.enabled==b.enabled &&
           a.hovered==b.hovered && a.pressed==b.pressed && a.focused==b.focused && a.editor==b.editor;
}
bool contains(ct_rect r, float x, float y) {
    if (x < r.x || x >= r.x+r.w || y < r.y || y >= r.y+r.h) return false;
    float radius = std::min({9.f, r.w/2, r.h/2});
    float dx = std::max(0.f, std::abs(x-r.x-r.w/2) - (r.w/2-radius));
    float dy = std::max(0.f, std::abs(y-r.y-r.h/2) - (r.h/2-radius));
    return dx*dx + dy*dy <= radius*radius;
}
}

ListModel::ListModel(std::vector<ListItem> rows) {
    if (rows.size()>keyRange) throw std::invalid_argument("too many list items");
    std::unordered_set<std::uint32_t> seen;
    seen.reserve(rows.size());
    for (auto& item : rows)
        if (!seen.insert(item.key).second) throw std::invalid_argument("duplicate list key");
    data = std::make_shared<const std::vector<ListItem>>(std::move(rows));
}
const ListItem& ListModel::at(std::size_t i) const {
    if (i>=size()) throw std::out_of_range("list index");
    return (*data)[order ? (*order)[i] : i];
}
bool ListModel::operator==(const ListModel& other) const {
    if (data==other.data && order==other.order) return true;
    if (size()!=other.size()) return false;
    for (std::size_t i=0;i<size();++i) if (at(i)!=other.at(i)) return false;
    return true;
}

struct Column::State {
    struct Field {
        EventOut<TextEdit> input;
        ValueOut<detail::Editor> state;
        EventOut<Unit> submit;
    };
    struct List {
        std::int64_t count;
        std::size_t limit;
        std::function<std::string(std::int64_t)> label;
        ValueOut<std::int64_t> first;
        EventOut<std::int64_t> scroll, activate;
        std::optional<ValueOut<ListModel>> model{};
    };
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
        std::optional<List> list{};
        RowPaint custom{};
        std::optional<Field> field{};
    };
    Graph& graph;
    ColumnStyle style;
    std::vector<Row> rows;
    std::map<std::string,std::size_t> keys;
    Snapshot view{};
    ViewStats stats{};
    Arrange arrange;
    std::vector<ct_rect> boxes;
    std::vector<std::size_t> targets;
    std::vector<std::pair<std::size_t,float>> constraints;
    std::vector<std::pair<std::size_t,std::uint64_t>> listSizes;
    bool layoutDirty = true, paintDirty = false, building = false;
    const ListModel* model(const List& list) const {
        if (!list.model) return nullptr;
        return &std::any_cast<const ListModel&>(graph.internalRead(list.model->erase()));
    }
    std::uint64_t layoutRows(const List& list) const {
        auto items = model(list);
        auto n = items ? std::uint64_t(items->size()) : std::uint64_t(list.count);
        return list.limit ? std::min(n,std::uint64_t(list.limit)) : n;
    }
    bool needsLayout(int w,int h) const {
        if (layoutDirty || w!=view.width || h!=view.height) return true;
        if (view.frame != graph.frame()) {
            for (auto [i,old] : constraints)
                if (old!=std::any_cast<float>(graph.internalRead(rows[i].height->erase()))) return true;
            for (auto [i,old] : listSizes)
                if (old!=layoutRows(*rows[i].list)) return true;
        }
        return false;
    }
    void layout(int width,int height) {
        layoutDirty = true;
        boxes.clear();
        constraints.clear();
        listSizes.clear();
        float pad=style.padding, y=pad;
        for (auto& row : rows) {
            y += row.style.before;
            float h = row.style.height;
            if (row.height) {
                h = std::any_cast<float>(graph.internalRead(row.height->erase()));
                constraints.emplace_back(boxes.size(),h);
            } else if (row.list) {
                auto n = layoutRows(*row.list);
                if (row.list->model) listSizes.emplace_back(boxes.size(),n);
                h = std::min(float(height),n ? (h+style.gap)*float(n)-style.gap : 0.f);
            }
            boxes.push_back({pad,y,std::max(0.f,width-2*pad),h});
            y += h+style.gap;
        }
        if (arrange) graph.project([&]{ arrange(width,height,boxes); });
        for (auto& b : boxes) {
            if (!std::isfinite(b.x) || !std::isfinite(b.y) || !std::isfinite(b.w) ||
                !std::isfinite(b.h) || b.x<0 || b.y<0 || b.w<0 || b.h<0)
                throw std::invalid_argument("invalid layout bounds");
            b.w = std::clamp(width-b.x,0.f,b.w);
            b.h = std::clamp(height-b.y,0.f,b.h);
        }
    }
    // Row ids are monotonic. Lists reserve one contiguous range, even though
    // only a slice appears in the published snapshot.
    const Row& owner(std::uint64_t id) const {
        return *std::prev(std::ranges::upper_bound(rows,id,{},&Row::id));
    }
    const Row& target(std::size_t i) const { return owner(view.rows[i].id); }
    using Target = std::optional<std::size_t>;
    Target focus, capture;
    TextView composition;
    void setFocus(Target next) {
        if (focus!=next) composition={};
        focus=next;
    }
    struct Domain { Scope scope; std::optional<std::uint64_t> restore; };
    std::vector<Domain> domains;
    std::uint64_t revision = 0, nextId = 1;
    bool allowed(const Row& row) const {
        return domains.empty() || graph.within(row.scope,domains.back().scope);
    }
    void refreshDomain(std::optional<std::uint64_t> restore = {}) {
        setFocus({});
        if (capture && !allowed(target(*capture))) cancel();
        for (std::size_t i=0;i<view.rows.size();++i) {
            auto& item = view.rows[i];
            bool enabled = allowed(target(i));
            if (item.enabled!=enabled) paintDirty = true;
            item.enabled = enabled;
            if (item.id == restore && item.canFocus()) focus = i;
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
    void check(const std::string& key, RowStyle s, bool list = false) const {
        if (building || graph.editing() != editing || (initialized && !editing)) throw std::logic_error("column already initialized");
        if (nextId==std::numeric_limits<std::uint64_t>::max()) throw std::overflow_error("row id exhausted");
        auto full = graph.qualify(key);
        auto it = keys.find(full);
        if (key.empty() || (it != keys.end() && graph.alive(rows[it->second].scope)))
            throw std::invalid_argument("empty or duplicate row key: " + key);
        for (auto pos = full.find('/'); pos != std::string::npos; pos = full.find('/',pos+1)) {
            it = keys.find(full.substr(0,pos));
            if (it != keys.end() && rows[it->second].list && graph.alive(rows[it->second].scope))
                throw std::invalid_argument("reserved list key: " + key);
        }
        if (list) {
            auto prefix = full + "/";
            for (it=keys.lower_bound(prefix); it!=keys.end() && it->first.starts_with(prefix); ++it)
                if (graph.alive(rows[it->second].scope)) throw std::invalid_argument("list key collision");
        }
        if (!dimension(s.height) || !dimension(s.before) || s.pixels < 1 || s.pixels > 256)
            throw std::invalid_argument("invalid row style: " + key);
    }
    void add(Row row) {
        keys[row.key] = rows.size();
        rows.push_back(std::move(row));
    }
    Target hit() const {
        for (auto it=targets.rbegin(); it!=targets.rend(); ++it) {
            auto& row = view.rows[*it];
            if (row.canFocus() && contains(row.bounds,x,y)) return *it;
        }
        return {};
    }
    void indexTargets() {
        targets.clear();
        for (std::size_t i=0; i<view.rows.size(); ++i) {
            auto& row = view.rows[i];
            if ((row.role==Role::Button || row.role==Role::TextField) && row.bounds.w>0 && row.bounds.h>0)
                targets.push_back(i);
        }
    }
    void send(std::size_t i, Action a) {
        auto& r = target(i);
        if (r.list) {
            if (a == Action::ReleaseInside || a == Action::Keyboard || a == Action::Invoke)
                graph.internalSend(r.list->activate.erase(),std::int64_t(view.rows[i].id-r.id));
        } else graph.internalSend(r.route->erase(), a);
    }
    void cancel() {
        if (capture) send(*capture, Action::Cancel);
        capture.reset();
    }
    void tab(bool reverse) {
        auto n = view.rows.size();
        for (std::size_t step=0; step<n; ++step) {
            auto i = reverse ? (focus.value_or(n)+n-1-step)%n : (focus ? *focus+1+step : step)%n;
            if (view.rows[i].canFocus()) { setFocus(i); return; }
        }
        setFocus({});
    }
};

Column::Column(Graph& g, ColumnStyle style) : state(std::make_unique<State>(g,style)) {}
Column::~Column() = default;
void Column::text(std::string key, std::string label, RowStyle style) {
    state->check(key,style);
    state->add({state->graph.qualify(key), std::move(label), style, Role::Text, false, {}, {}, {},state->graph.scope(),state->nextId++});
}
void Column::backend(std::string key, RowStyle style) {
    text(std::move(key), {}, style);
    state->rows.back().backend = true;
}
Number Column::number(std::string key, std::string name, RowStyle style) {
    state->check(key,style);
    auto node = state->graph.map<std::int64_t,std::string>(key, [](auto n){ return std::to_string(n); });
    state->add({state->graph.qualify(key), std::move(name), style, Role::Number, false, node.out, {}, {},state->graph.scope(),state->nextId++});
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
    state->add({state->graph.qualify(key), std::move(label), style, Role::Button, false, {}, route, {},g.scope(),state->nextId++});
    return {recognize.out};
}
TextField Column::textField(std::string key,std::string label,std::string initial,RowStyle style) {
    state->check(key,style);
    int end=detail::validateText(initial);
    auto& g=graph();
    auto input=g.events<TextEdit>(key+"/edit");
    auto editor=g.fold<TextEdit>(key+"/state",detail::Editor{std::move(initial),end,end},detail::reduceEdit);
    auto text=g.map<detail::Editor,std::string>(key+"/value",[](const auto& s){return s.value;});
    auto inserted=g.filterMap<TextEdit,std::string>(key+"/insert",[](const TextEdit& e)->std::optional<std::string>{
        if (e.kind==EditKind::Insert) return e.text;
        return {};
    });
    auto submit=g.events<Unit>(key+"/submit");
    g.wire(input,editor.in,Policy::Immediate);
    g.wire(input,inserted.in,Policy::Immediate);
    g.wire(editor.value,text.in);
    State::Row row{g.qualify(key),std::move(label),style,Role::TextField,false,{},{},{},g.scope(),state->nextId++};
    row.field=State::Field{input,editor.value,submit};
    state->add(std::move(row));
    return {text.out,inserted.out,submit};
}
ListPorts Column::virtualList(std::string key, std::int64_t count,
        std::function<std::string(std::int64_t)> label, RowStyle style, std::size_t maxRows) {
    auto& s = *state;
    s.check(key,style,true);
    if (count < 0 || !label || style.height < 1 ||
        std::uint64_t(count) >= std::numeric_limits<std::uint64_t>::max()-s.nextId)
        throw std::invalid_argument("invalid virtual list");
    auto& g = s.graph;
    auto first = g.map<std::int64_t,std::int64_t>(key+"/first",[count](auto n){
        return std::clamp<std::int64_t>(n,0,std::max<std::int64_t>(0,count-1));
    });
    auto scroll = g.events<std::int64_t>(key+"/scroll");
    auto activate = g.events<std::int64_t>(key+"/activate");
    s.add({g.qualify(key),{},style,Role::Button,false,{},{},{},g.scope(),s.nextId,
           State::List{count,maxRows,std::move(label),first.out,scroll,activate}});
    s.nextId += std::max<std::int64_t>(count,1);
    return {first.in,scroll,activate};
}
KeyedListPorts Column::keyedList(std::string key, RowStyle style, std::size_t maxRows) {
    auto& s = *state;
    s.check(key,style,true);
    if (style.height < 1 || keyRange >= std::numeric_limits<std::uint64_t>::max()-s.nextId)
        throw std::invalid_argument("invalid keyed list");
    auto& g = s.graph;
    auto items = g.map<ListModel,ListModel>(key+"/items",[](const ListModel& m){ return m; });
    auto first = g.map<std::int64_t,std::int64_t>(key+"/first",[](auto n){return std::max<std::int64_t>(0,n);});
    auto scroll = g.events<std::int64_t>(key+"/scroll");
    auto activate = g.events<std::int64_t>(key+"/activate");
    s.add({g.qualify(key),{},style,Role::Button,false,{},{},{},g.scope(),s.nextId,
           State::List{0,maxRows,{},first.out,scroll,activate,items.out}});
    // Reserve numbers only. No per-item UI objects or translation table.
    s.nextId += keyRange;
    return {items.in,first.in,scroll,activate};
}
void Column::setLayout(Arrange layout) {
    if (state->building || state->initialized || graph().editing() || graph().scope().generation())
        throw std::logic_error("layout requires initial root scope");
    state->arrange = std::move(layout);
}
void Column::setPaint(const std::string& key, RowPaint paint) {
    auto& s = *state;
    if (s.building || s.graph.editing()!=s.editing || (s.initialized && !s.editing)) throw std::logic_error("column already initialized");
    auto it = s.keys.find(s.graph.qualify(key));
    if (it == s.keys.end() || !s.graph.alive(s.rows[it->second].scope))
        throw std::invalid_argument("unknown row: "+key);
    s.rows[it->second].custom = std::move(paint);
    s.paintDirty = true;
}
ViewStats Column::stats() const { return state->stats; }
void Column::bindHeight(const std::string& key, ValueOut<float> source) {
    auto& s = *state;
    if (s.building || s.graph.editing() != s.editing || (s.initialized && !s.editing)) throw std::logic_error("column already initialized");
    for (auto& row : s.rows) if (row.key == s.graph.qualify(key) && s.graph.alive(row.scope)) {
        if (row.height || row.list) throw std::invalid_argument("height already bound or fixed list pitch");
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
    if (state->building) throw std::logic_error("column is building");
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
    if (s.building) throw std::logic_error("recursive column access during layout or drawing");
    if (s.graph.editing()) throw std::logic_error("input during graph edit");
    if (s.revision == s.graph.revision()) return;
    s.revision = s.graph.revision();
    s.interactionDirty = true;
    s.layoutDirty = true;
    // Retain surviving targets by identity, even when earlier siblings are removed.
    auto remap = [&](State::Target& target) {
        if (!target) return;
        if (!s.graph.alive(s.target(*target).scope)) { target.reset(); return; }
        *target -= std::count_if(s.view.rows.begin(),s.view.rows.begin()+*target,
            [&](auto& r){ return !s.graph.alive(s.owner(r.id).scope); });
    };
    auto lost = s.focus && !s.graph.alive(s.target(*s.focus).scope);
    if (lost) s.composition={};
    std::size_t survivingBefore = 0;
    if (lost) survivingBefore = std::count_if(s.view.rows.begin(),s.view.rows.begin()+*s.focus,
        [&](auto& r){ return s.graph.alive(s.owner(r.id).scope); });
    remap(s.focus);
    remap(s.capture);
    std::erase_if(s.view.rows,[&](auto& r){ return !s.graph.alive(s.owner(r.id).scope); });
    s.indexTargets();
    if (std::erase_if(s.rows,[&](auto& row){ return !s.graph.alive(row.scope); })) {
        s.keys.clear();
        for (std::size_t i=0;i<s.rows.size();++i) s.keys.emplace(s.rows[i].key,i);
    }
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
    if (s.focus) restore = s.view.rows[*s.focus].id;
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
        if (s.view.rows[i].id == id && s.view.rows[i].canFocus()) {
            if (graph().recording()) graph().note("focus "+std::to_string(id));
            s.setFocus(i);
            s.interactionDirty = true;
            return true;
        }
    return false;
}
const RowSnapshot* Column::focusedField() const {
    synchronize();
    auto& s=*state;
    if (!s.focus) return nullptr;
    const auto& row=s.view.rows[*s.focus];
    return row.editor && row.canFocus() ? &row : nullptr;
}
bool Column::editText(TextEdit e) {
    using enum EditKind;
    if (!focusedField()) return false;
    auto& s=*state;
    if (e.kind<Insert || e.kind>Compose || (e.kind!=Insert && e.kind!=Compose && !e.text.empty()))
        throw std::invalid_argument("invalid edit");
    if (e.kind!=Compose && e.kind!=Insert && !s.composition.preedit.empty()) return false;
    if (e.kind==Insert && e.text.empty()) return false;
    int count=detail::validateText(e.text);
    if (graph().recording()) {
        graph().note("text "+std::to_string(int(e.kind))+" "+std::to_string(e.start)+" "+
                     std::to_string(e.length)+" "+std::to_string(e.extend)+" "+detail::field(e.text));
    }
    s.interactionDirty=true;
    if (e.kind==Compose) {
        int start=e.start<0 ? count : std::min(e.start,count);
        s.composition={0,0,std::move(e.text),start,std::clamp(e.length,0,count-start)};
    } else {
        s.composition={};
        graph().internalSend(s.target(*s.focus).field->input.erase(),std::move(e));
    }
    return true;
}
void Column::route(Input in) {
    synchronize();
    auto& s = *state;
    if (!s.initialized) throw std::logic_error("route requires initial snapshot");
    if (graph().recording()) {
        auto line = detail::output();
        line<<"route "<<int(in.kind)<<' '<<in.x<<' '<<in.y<<' '<<in.shift<<' '<<in.repeat;
        if (in.kind == InputKind::Scroll) line<<' '<<in.lines;
        graph().note(line.str());
    }
    using enum InputKind;
    if (in.kind == Move && !s.interactionDirty) {
        s.x = in.x;
        s.y = in.y;
        s.interactionDirty = std::ranges::any_of(s.targets,[&](auto i) {
            auto& row = s.view.rows[i];
            return row.hovered != (row.canFocus() && contains(row.bounds,s.x,s.y));
        });
        return;
    }
    s.interactionDirty = true;
    switch (in.kind) {
    case Scroll:
        // Wheel events target the list viewport (including gaps). A regular
        // button painted on top blocks the wheel from reaching a list below.
        if (in.lines && s.boxes.size()==s.rows.size() && !s.layoutDirty) {
            for (auto i=s.rows.size(); i>0; --i) {
                auto& r = s.rows[i-1];
                auto b = s.boxes[i-1];
                if (!s.allowed(r) || in.x<b.x || in.x>=b.x+b.w || in.y<b.y || in.y>=b.y+b.h) continue;
                if (r.list) s.graph.internalSend(r.list->scroll.erase(),std::int64_t(in.lines));
                if (r.role == Role::Button || r.field) break;
            }
        }
        break;
    case Move: case Down: case Up:
        s.x = in.x;
        s.y = in.y;
        if (in.kind == Down && !s.capture) {
            s.setFocus(s.hit());
            if (s.focus && s.view.rows[*s.focus].canInvoke()) s.capture=s.focus;
            if (s.capture) s.send(*s.capture, Action::Press);
        } else if (in.kind == Up && s.capture) {
            s.send(*s.capture, s.hit() == s.capture ? Action::ReleaseInside : Action::ReleaseOutside);
            s.capture.reset();
        }
        break;
    case Blur:
        s.cancel();
        s.setFocus({});
        [[fallthrough]];
    case Leave: s.x = s.y = -1; break;
    case Cancel: s.cancel(); s.composition={}; break;
    case Tab: if (!in.repeat) s.tab(in.shift); break;
    case Enter: case Space:
        if (s.focus && !in.repeat) {
            auto& r=s.target(*s.focus);
            if (r.field) {
                if (in.kind==Enter && s.composition.preedit.empty())
                    s.graph.internalSend(r.field->submit.erase(),Unit{});
            } else s.send(*s.focus, Action::Keyboard);
        }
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
    if (s.initialized && !s.layoutDirty && !s.interactionDirty && s.view.width == width && s.view.height == height &&
        s.view.frame == s.graph.frame() && s.backendName == backend) return s.view;
    struct Guard {
        bool& busy;
        explicit Guard(bool& b) : busy(b) { busy = true; }
        ~Guard() { busy = false; }
    } guard(s.building);
    ViewStats stats{s.stats.layoutPasses};
    if (s.needsLayout(width,height)) {
        s.layout(width,height);
        ++stats.layoutPasses;
    }
    Snapshot next{width,height,s.graph.frame(),{}};
    next.rows.reserve(s.rows.size());
    State::Target focus, capture;
    // Owner ranges stay ordered. Only a keyed list may permute its contents.
    // Index that previous visible slice alone, leaving static lists on the merge path.
    std::size_t previous = 0;
    std::unordered_map<std::uint64_t,std::size_t> keyed;
    for (std::size_t i=0;i<s.rows.size();++i) {
        const auto& r = s.rows[i];
        auto box = s.boxes[i];
        const bool enabled = s.allowed(r);
        const auto* items = r.list ? s.model(*r.list) : nullptr;
        if (items) {
            keyed.clear();
            while (previous<s.view.rows.size() && s.view.rows[previous].id<r.id+keyRange) {
                auto id = s.view.rows[previous].id;
                if (id>=r.id) keyed.emplace(id,previous);
                ++previous;
            }
        }
        auto append = [&](std::uint64_t id, ct_rect rect, std::int64_t index, const ListItem* item=nullptr) {
            auto prior = s.view.rows.size();
            if (item) {
                auto found = keyed.find(id);
                if (found!=keyed.end()) prior = found->second;
            } else {
                while (previous<s.view.rows.size() && s.view.rows[previous].id<id) ++previous;
                if (previous<s.view.rows.size() && s.view.rows[previous].id==id) prior = previous;
            }
            const RowSnapshot* old = prior<s.view.rows.size() ? &s.view.rows[prior] : nullptr;
            bool active = enabled && (r.role==Role::Button || r.field) && rect.w>0 && rect.h>0;
            bool held = active && old && s.capture==prior;
            bool selected = active && old && s.focus==prior;
            if (held) capture = next.rows.size();
            if (selected) focus = next.rows.size();
            std::string name;
            if (item) {
                name = item->label;
                if (!old || old->name!=name) ++stats.generated;
            } else if (r.list) {
                if (old) name = old->name;
                else {
                    s.graph.project([&]{ name = r.list->label(index); });
                    ++stats.generated;
                }
            } else name = r.backend ? backend : r.name;
            auto text = r.formatted ? std::any_cast<std::string>(s.graph.internalRead(r.formatted->erase())) : name;
            auto key = r.list ? r.key+"/"+std::to_string(index) : r.key;
            RowSnapshot row{std::move(key),std::move(name),std::move(text),r.role,rect,r.style.pixels,
                            r.style.color,active && contains(rect,s.x,s.y),held,selected,id,enabled,{}};
            if (r.field) {
                const auto& editor=std::any_cast<const detail::Editor&>(s.graph.internalRead(r.field->state.erase()));
                row.text=editor.value;
                row.editor=selected ? s.composition : TextView{};
                row.editor->caret=editor.caret;
                row.editor->anchor=editor.anchor;
            }
            if (rect.w>0 && rect.h>0) {
                if (old && old->drawing && !s.paintDirty && sameVisual(row,*old)) {
                    row.drawing = old->drawing;
                    ++stats.reused;
                } else {
                    if (r.custom) s.graph.project([&]{ row.drawing = detail::draw(row,r.custom); });
                    else row.drawing = detail::draw(row,{});
                    ++stats.painted;
                }
            }
            next.rows.push_back(std::move(row));
        };
        if (!r.list) { append(r.id,box,0); continue; }
        if (box.w<=0 || box.h<=0) continue;
        auto first = std::any_cast<std::int64_t>(s.graph.internalRead(r.list->first.erase()));
        auto count = items ? std::int64_t(items->size()) : r.list->count;
        if (!count) continue;
        first = std::min(first,count-1);
        float pitch = r.style.height+s.style.gap;
        for (std::int64_t k=0; k<count-first; ++k) {
            float offset = float(k)*pitch;
            if (offset>=box.h || (r.list->limit && std::uint64_t(k)>=r.list->limit)) break;
            ct_rect rect{box.x,box.y+offset,box.w,std::min(r.style.height,box.h-offset)};
            auto item = items ? &items->at(std::size_t(first+k)) : nullptr;
            auto key = item ? std::int64_t(item->key) : first+k;
            append(r.id+key,rect,key,item);
        }
    }
    if (s.capture && !capture) s.cancel();
    if (!focus) s.composition={};
    s.focus = focus;
    s.capture = capture;
    s.view = std::move(next);
    s.indexTargets();
    s.stats = stats;
    s.layoutDirty = s.paintDirty = false;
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
        if (values && row.editor) {
            auto& e=*row.editor;
            out << ",\"caret\":" << e.caret << ",\"anchor\":" << e.anchor
                << ",\"preedit\":" << quote(e.preedit) << ",\"start\":" << e.start << ",\"length\":" << e.length;
        }
        out << '}';
    }
    out << "]}";
    return out.str();
}
}
