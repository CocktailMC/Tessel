#include <tessel/column.hpp>
#include "debug_text.hpp"
#include <charconv>
#include <cmath>
#include <deque>
#include <algorithm>
#include <atomic>
#include <thread>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <streambuf>
#include <unordered_map>
#include <unordered_set>

namespace tessel {
using Id = std::size_t;
struct Graph::Jobs {
    struct Task {
        Scope scope;
        Slot destination;
        std::optional<Slot> failure;
        Id horizon = 0;
        std::atomic<bool> ready{false};
        Any result;
        std::exception_ptr error;
        std::jthread worker;
        Task(Scope s, Slot dest) : scope(s), destination(dest) {}
    };
    std::vector<std::unique_ptr<Task>> tasks;
    bool dispatching = false;
    bool recording = false, payloads = false;
    std::exception_ptr recordingError;
    std::string tape;
    std::uint64_t nextScope = 1;
    Id nextWire = 0;
    ~Jobs() {
        for (auto& t : tasks) t->worker.request_stop();
    }
};

struct Graph::Impl {
    using Generation = std::uint64_t;
    struct Domain { Generation parent; std::string path; };
    std::map<Generation,Domain> domains{{0,{0,""}}};
    Generation current = 0, revision = 0;
    bool editing = false;
    bool within(Generation child, Generation ancestor) const {
        if (!domains.contains(child)) return false;
        while (child != ancestor && child) child = domains.at(child).parent;
        return child == ancestor;
    }
    struct Endpoint {
        Spec spec;
        Id node;
        Direction dir;
        Any committed;
        std::optional<Id> incoming;
        std::vector<Id> outgoing;
        Generation visible;
        std::shared_ptr<void> token;
        std::uint64_t version = 0;
        std::uint64_t changedAt = 0;
    };
    // Each P0 operator has contiguous inputs followed by exactly one output.
    struct Node {
        std::string key;
        Op op;
        Id first, out;
        Eval eval;
        Generation owner;
        Id rank = 0;
        bool live = true;
    };
    struct Wire { Id src, dst; Policy policy; Id serial; };
    struct Message {
        Id slot;
        Any data;
        std::optional<Id> via; // empty for source and time-boundary publications
        Id horizon = std::numeric_limits<Id>::max(); // wires existing at event creation
        Generation origin = 0; // task scope, even when the destination belongs to the root
    };
    using Queue = std::deque<Message>;
    std::unordered_set<std::string> keys;
    std::vector<Node> nodes;
    std::vector<Endpoint> slots;
    std::vector<Wire> wires;
    std::set<Id> added;
    std::set<Id> disconnected;
    bool ranked = false;
    Id planBuilds = 0, planVisits = 0, computations = 0;
    // Reuse storage by arity. Handles keep a separate identity across reuse.
    std::map<Id,std::vector<Id>> freeNodes;
    std::vector<Id> freeWires;
    std::unordered_map<Id,Id> wireIndex;
    Id wireLimit = 0;
    Queue deferred, external;
    std::vector<Delivery> trace;
    std::uint64_t frame = 0;
    bool sealed = false, busy = false;

    struct Guard {
        Impl& g;
        explicit Guard(Impl& graph) : g(graph) {
            if (g.busy) throw std::logic_error("recursive graph execution");
            g.busy = true;
        }
        ~Guard() { g.busy = false; }
    };
    void editable() const {
        if (busy || sealed) throw std::logic_error("graph topology is sealed");
    }
    std::string path(Id s) const {
        return nodes[slots[s].node].key + "." + slots[s].spec.name;
    }
    static bool boundary(Op op) {
        return op == Op::Delay || op == Op::DelayEvent || op == Op::Changes;
    }

    // Remove only internal clocked dependencies. Deferred wires still count.
    std::vector<Id> plan() {
        std::vector<Id> degree(nodes.size()), order;
        Id live = 0;
        for (Id i = 0; i < nodes.size(); ++i) {
            auto& n = nodes[i];
            if (!n.live) continue;
            ++live;
            for (Id s = n.first; s < n.out; ++s)
                if (!slots[s].incoming) throw std::invalid_argument("missing input: " + path(s));
            degree[i] = boundary(n.op) ? 0 : n.out - n.first;
            if (!degree[i]) order.push_back(i);
        }
        for (Id j = 0; j < order.size(); ++j) {
            auto& n = nodes[order[j]];
            n.rank = j;
            for (Id w : slots[n.out].outgoing) {
                Id dst = slots[wires[w].dst].node;
                if (!boundary(nodes[dst].op) && --degree[dst] == 0) order.push_back(dst);
            }
        }
        if (order.size() != live) {
            // Walk residual predecessors until one repeats, then print only the cycle.
            Id i = 0;
            while (!degree[i]) ++i;
            std::vector<Id> chain;
            std::unordered_map<Id, Id> seen;
            while (!seen.contains(i)) {
                seen[i] = chain.size();
                for (Id s = nodes[i].first; s < nodes[i].out; ++s) {
                    Id w = *slots[s].incoming;
                    Id pred = slots[wires[w].src].node;
                    if (degree[pred]) { chain.push_back(w); i = pred; break; }
                }
            }
            std::string error = "cycle: " + path(nodes[i].out);
            for (Id j = chain.size(); j > seen[i]; --j) {
                Id dst = wires[chain[j-1]].dst;
                error += " -> " + path(dst) + " -> " + path(nodes[slots[dst].node].out);
            }
            throw std::invalid_argument(error);
        }
        return order;
    }

    // Sparse transaction. A failed evaluation leaves committed data and queues intact.
    struct Batch {
        Impl& g;
        std::unordered_map<Id, Any> working;
        std::vector<Delivery> log;
        Queue immediate, events, next, effects;
        std::map<Id, std::map<Id, Any>> dirty; // topo rank -> wire -> final payload
        std::map<Id, Any> later;
        std::set<Id> samples;
        Id horizon = std::numeric_limits<Id>::max();

        Generation origin = 0;

        Id computations = 0;
        explicit Batch(Impl& graph) : g(graph) {}
        const Any& get(Id s) const {
            auto it = working.find(s);
            return it == working.end() ? g.slots[s].committed : it->second;
        }
        bool update(Id s, const Any& data) {
            auto& slot = g.slots[s];
            if (get(s).has_value() && slot.spec.equal(get(s), data)) return false;
            working[s] = data;
            return true;
        }
        static bool computesValue(Op op) { return op==Op::Compute || op==Op::ResetFold; }
        Any compute(const Node& n) {
            ++computations;
            if (n.op==Op::ResetFold) return n.eval(get(n.first),{});
            return n.eval(get(n.first), n.out == n.first+2 ? get(n.first+1) : Any{});
        }
        void initialize() {
            // Previous ranks remain a valid topological order if the node set
            // is unchanged and every new combinational edge goes forward.
            bool reuse = g.ranked;
            for (Id w : g.added) {
                auto& wire = g.wires[w];
                auto& src = g.nodes[g.slots[wire.src].node];
                auto& dst = g.nodes[g.slots[wire.dst].node];
                if (!boundary(dst.op) && src.rank >= dst.rank) reuse = false;
            }
            std::map<Id,Id> affected;
            auto enqueue = [&](Id i) { affected.emplace(g.nodes[i].rank,i); };
            g.planVisits = 0;
            // Preserve in-flight deliveries on unchanged wires. Only new bindings
            // and downstream changes need initialization, including new delayed inputs.
            auto visit = [&](Id i) {
                ++g.planVisits;
                auto& n = g.nodes[i];
                bool changed = !g.slots[n.out].committed.has_value();
                for (Id s=n.first; s<n.out; ++s) changed |= working.contains(s);
                if (computesValue(n.op) && changed) update(n.out, compute(n));
                if (g.slots[n.out].spec.kind != Kind::Value) return;
                for (Id w : g.slots[n.out].outgoing) {
                    auto& wire = g.wires[w];
                    if (!g.added.contains(w) && !working.contains(n.out)) continue;
                    if (!g.added.contains(w) && wire.policy == Policy::Deferred) {
                        std::erase_if(g.deferred,[&](auto& m){ return m.via == w; });
                        later[w] = get(n.out);
                    } else if (update(wire.dst,get(n.out))) {
                        Id target = g.slots[wire.dst].node;
                        if (g.nodes[target].op == Op::Delay) {
                            std::erase_if(g.deferred,[&](auto& m){ return m.slot == g.nodes[target].out; });
                            samples.insert(target);
                        } else if (reuse && computesValue(g.nodes[target].op)) enqueue(target);
                    }
                }
            };
            if (reuse) {
                for (Id dst : g.disconnected)
                    if (!g.slots[dst].incoming)
                        throw std::invalid_argument("missing input: " + g.path(dst));
                for (Id w : g.added) enqueue(g.slots[g.wires[w].src].node);
                while (!affected.empty()) {
                    auto entry = affected.extract(affected.begin());
                    visit(entry.mapped());
                }
            } else {
                for (Id i : g.plan()) visit(i);
                ++g.planBuilds;
            }
            next = g.deferred;
            finish();
            g.ranked = true;
            g.added.clear();
            g.disconnected.clear();
        }
        void publish(Id out, const Any& data) {
            auto& s = g.slots[out];
            bool value = s.spec.kind == Kind::Value;
            if (value && !update(out, data)) return;
            for (Id w : s.outgoing) {
                auto& wire = g.wires[w];
                if (!value && wire.serial >= horizon) continue;
                Id dst = wire.dst;
                switch (wire.policy) {
                case Policy::Immediate:
                    immediate.push_back({dst, data, w, horizon, origin});
                    break;
                case Policy::Batched:
                    if (value) dirty[g.nodes[g.slots[dst].node].rank][w] = data;
                    else events.push_back({dst, data, w, horizon, origin});
                    break;
                case Policy::Deferred:
                    if (value) later[w] = data;
                    else next.push_back({dst, data, w, horizon, origin});
                    break;
                }
            }
        }
        void record(Id w) {
            auto& wire = g.wires[w];
            log.push_back({g.frame+1, wire.serial, g.path(wire.src), g.path(wire.dst), wire.policy});
        }
        void changed(Id i) {
            auto& n = g.nodes[i];
            if (computesValue(n.op)) publish(n.out, compute(n));
            else if (boundary(n.op)) samples.insert(i);
        }
        void deliver(const Message& m) {
            horizon = m.horizon;
            origin = m.origin;
            if (!m.via) { publish(m.slot, m.data); return; }
            Id i = g.slots[m.slot].node;
            auto& n = g.nodes[i];
            if (g.slots[m.slot].spec.kind == Kind::Value) {
                if (update(m.slot, m.data)) { record(*m.via); changed(i); }
                return;
            }
            record(*m.via);
            switch (n.op) {
            case Op::ResetFold: case Op::Fold: publish(n.out, n.eval(get(n.out), m.data)); break;
            case Op::Effect:
                effects.push_back(m);
                effects.back().via = g.wires[*m.via].serial;
                break;
            case Op::FilterMap:
                if (auto event = n.eval(m.data, {}); event.has_value()) publish(n.out, event);
                break;
            case Op::FilterMapWith:
                if (auto event = n.eval(get(n.first), m.data); event.has_value()) publish(n.out, event);
                break;
            case Op::Relay: publish(n.out, m.data); break;
            case Op::DelayEvent: next.push_back({n.out, m.data, {}, horizon, origin}); break;
            default: throw std::logic_error("unexpected event target");
            }
        }
        void drain() {
            while (!immediate.empty()) {
                deliver(immediate.front());
                immediate.pop_front();
            }
        }
        void run() {
            // Keep descendants of one root ahead of the next root in the batched lane.
            std::vector<Queue> roots;
            auto input = [&](const Message& m) {
                deliver(m);
                drain();
                if (!events.empty()) {
                    roots.emplace_back();
                    roots.back().swap(events);
                }
            };
            // Deferred values from the same snapshot arrive together. Install
            // both sides of a join before evaluating it or dispatching events.
            std::map<Id, Id> arrivals;
            for (auto& m : g.deferred) {
                auto& s = g.slots[m.slot];
                if (s.spec.kind == Kind::Value && m.via && update(m.slot, m.data)) {
                    record(*m.via);
                    arrivals[g.nodes[s.node].rank] = s.node;
                }
            }
            for (auto [rank, node] : arrivals) { changed(node); drain(); }
            for (auto& m : g.deferred)
                if (g.slots[m.slot].spec.kind == Kind::Value && !m.via) input(m);
            for (auto& m : g.deferred)
                if (g.slots[m.slot].spec.kind == Kind::Event) input(m);
            for (auto& m : g.external) input(m);
            for (auto& root : roots) {
                events.swap(root);
                while (!events.empty()) {
                    deliver(events.front());
                    events.pop_front();
                    drain();
                }
            }
            while (!dirty.empty()) {
                auto group = dirty.extract(dirty.begin());
                bool modified = false;
                Id node = 0;
                for (auto& [w, data] : group.mapped()) {
                    Id dst = g.wires[w].dst;
                    node = g.slots[dst].node;
                    if (update(dst, data)) { record(w); modified = true; }
                }
                if (modified) { changed(node); drain(); }
            }
            finish();
        }
        void finish() {
            origin = 0;
            horizon = g.wireLimit;
            for (auto& [w, data] : later) {
                Id dst = g.wires[w].dst;
                if (!g.slots[dst].spec.equal(get(dst), data)) next.push_back({dst, data, w, horizon, origin});
            }
            for (Id i : samples) {
                auto& n = g.nodes[i];
                auto& in = g.slots[n.first];
                auto& old = n.op == Op::Delay ? get(n.out) : in.committed;
                if (old.has_value() && !in.spec.equal(get(n.first), old))
                    next.push_back({n.out, get(n.first), {}, horizon});
            }
            for (auto& [s, data] : working) {
                auto& slot = g.slots[s];
                slot.committed.swap(data);
                ++slot.version;
                slot.changedAt = g.frame + (g.sealed ? 1 : 0);
            }
            g.deferred.swap(next);
            g.trace.swap(log);
            g.computations = computations;
            if (g.sealed) g.external.clear();
        }
    };
};

Graph::Graph() : jobs(std::make_unique<Jobs>()), identity(std::make_shared<int>()), impl(std::make_shared<Impl>()) {}
Graph::~Graph() { jobs.reset(); }
Id Graph::add(std::string key, Op op, std::vector<Spec> specs, Any initial, Eval eval) {
    auto& g = *impl;
    g.editable();
    if (key.empty()) throw std::invalid_argument("empty or duplicate key");
    key = qualify(key);
    if (!g.keys.insert(key).second) throw std::invalid_argument("empty or duplicate key: " + key);
    g.ranked = false;
    auto& free = g.freeNodes[specs.size()];
    Id node = free.empty() ? g.nodes.size() : free.back();
    Id first = free.empty() ? g.slots.size() : g.nodes[node].first;
    Id out = first + specs.size()-1;
    for (Id i=first; i<=out; ++i) {
        auto dir = i == out ? Direction::Out : Direction::In;
        Impl::Endpoint slot{std::move(specs[i-first]),node,dir,{},{},{},g.current,std::make_shared<int>()};
        if (free.empty()) g.slots.push_back(std::move(slot));
        else g.slots[i] = std::move(slot);
    }
    g.slots[out].committed = std::move(initial);
    if (g.slots[out].committed.has_value()) g.slots[out].version = 1;
    Impl::Node def{std::move(key),op,first,out,std::move(eval),g.current};
    if (free.empty()) g.nodes.push_back(std::move(def));
    else { g.nodes[node] = std::move(def); free.pop_back(); }
    return first;
}
Id Graph::check(Slot s) const {
    if (s.id >= impl->slots.size() || !impl->slots[s.id].token ||
        s.owner.lock() != impl->slots[s.id].token) throw std::invalid_argument("foreign or expired slot");
    return s.id;
}
Id Graph::wireDynamic(Slot src, Slot dst, Policy policy) {
    auto& g = *impl;
    g.editable();
    Id a = check(src), b = check(dst);
    requireVisible(a);
    requireVisible(b);
    auto& from = g.slots[a];
    auto& to = g.slots[b];
    auto fail = [&](std::string why) {
        throw std::invalid_argument(g.path(a) + " -> " + g.path(b) + ": " + why);
    };
    if (from.dir != Direction::Out || to.dir != Direction::In) fail("expected Out -> In");
    if (from.spec.kind != to.spec.kind) fail("slot kind mismatch");
    if (from.spec.type != to.spec.type)
        fail(std::string("type mismatch: ") + from.spec.type.name() + " vs " + to.spec.type.name());
    if (to.incoming) fail("input already connected");
    if (policy != Policy::Immediate && policy != Policy::Batched && policy != Policy::Deferred)
        fail("unknown policy");
    Id w = g.freeWires.empty() ? g.wires.size() : g.freeWires.back();
    Impl::Wire wire{a,b,policy,jobs->nextWire++};
    if (g.freeWires.empty()) g.wires.push_back(wire);
    else { g.wires[w] = wire; g.freeWires.pop_back(); }
    g.wireIndex.emplace(wire.serial,w);
    g.wireLimit = jobs->nextWire;
    g.added.insert(w);
    from.outgoing.push_back(w);
    to.incoming = w;
    return g.wires[w].serial;
}
void Graph::validate() {
    if (impl->editing || impl->current) throw std::logic_error("cannot execute during construction");
    if (impl->sealed) return;
    Impl::Guard guard(*impl);
    Impl::Batch(*impl).initialize();
    impl->sealed = true;
}
void Graph::project(const std::function<void()>& render) {
    Impl::Guard guard(*impl);
    render();
}
void Graph::enqueue(Slot src, Any data) {
    auto id = check(src);
    requireVisible(id);
    if (recording() && !impl->busy && impl->nodes[impl->slots[id].node].op == Op::Source)
        noteSource(id,data,0,jobs->nextWire);
    internalSend(src,std::move(data));
}
void Graph::internalSend(Slot src, Any data) {
    Id s = check(src);
    auto& g = *impl;
    if (g.busy || g.nodes[g.slots[s].node].op != Op::Source)
        throw std::logic_error("only idle graph sources accept input: " + g.path(s));
    validate();
    g.external.push_back({s, std::move(data), {}, jobs->nextWire});
}
const Graph::Any& Graph::snapshot(Slot s) const {
    requireVisible(check(s));
    return internalRead(s);
}
const Graph::Any& Graph::internalRead(Slot s) const {
    Id id = check(s);
    if (!impl->sealed || impl->busy) throw std::logic_error("read requires an idle, validated graph");
    return impl->slots[id].committed;
}
std::uint64_t Graph::internalChangedAt(Slot s) const {
    return impl->slots[check(s)].changedAt;
}
// For the column's private, pure editor fold only. Resolve commands like
// SelectAll + Cut without running effects, committing a tick or keeping a
// second selection that could outlive discarded inputs or an unmount.
Graph::Any Graph::previewFold(Slot source, Slot state) const {
    auto result=internalRead(state);
    const auto& g=*impl;
    auto src=check(source);
    const auto& node=g.nodes[g.slots[check(state)].node];
    if (node.op!=Op::Fold) throw std::logic_error("expected an editor fold");
    auto incoming=g.slots[node.first].incoming;
    if (!incoming) return {};
    const auto& wire=g.wires[*incoming];
    if (wire.src!=src || wire.policy!=Policy::Immediate) return {};
    for (const auto& message:g.external)
        if (message.slot==src && wire.serial<message.horizon)
            result=node.eval(result,message.data);
    return result;
}
void Graph::tick() {
    validate();
    if (jobs->dispatching || impl->busy) throw std::logic_error("recursive graph execution");
    collect();
    Impl::Queue effects;
    {
        Impl::Guard guard(*impl);
        Impl::Batch batch(*impl);
        batch.run();
        effects.swap(batch.effects);
        ++impl->frame;
    }
    if (recording()) note("tick");
    if (replaying) return;
    jobs->dispatching = true;
    try {
        for (auto& message : effects) {
            // The preceding effect may have replaced the graph or removed this target.
            auto& slot = impl->slots[message.slot];
            if (!slot.token || !impl->wireIndex.contains(*message.via) || !impl->domains.contains(message.origin)) continue;
            auto apply = impl->nodes[slot.node].eval;
            apply(message.data,{});
        }
    } catch (...) { jobs->dispatching = false; throw; }
    jobs->dispatching = false;
}
void Graph::discardInputs() {
    if (impl->busy) throw std::logic_error("graph is executing");
    impl->external.clear();
    if (recording()) note("discard");
}
bool Graph::pending() const { return !impl->external.empty() || !impl->deferred.empty() ||
    std::ranges::any_of(jobs->tasks,[](auto& t){ return t->ready.load(); }); }
bool Graph::deferredAt(Slot source, Slot receiver) const {
    auto from=check(source);
    auto to=impl->slots[check(receiver)].node;
    return std::ranges::any_of(impl->deferred,[&](const auto& message) {
        return (message.via && impl->wires[*message.via].src==from) || impl->slots[message.slot].node==to;
    });
}
std::uint64_t Graph::frame() const { return impl->frame; }
GraphStats Graph::stats() const {
    auto& g = *impl;
    Id liveSlots = g.slots.size();
    for (const auto& [arity,free] : g.freeNodes) liveSlots -= arity * free.size();
    return {g.keys.size(),liveSlots,g.wireIndex.size(),g.domains.size()-1,
            g.external.size()+g.deferred.size(),g.planBuilds,g.planVisits,g.computations};
}
const std::vector<Delivery>& Graph::trace() const { return impl->trace; }

Slot Graph::handle(Id s) const { return Slot(impl->slots.at(s).token,s); }
std::uint64_t Graph::revision() const { return impl->revision; }
bool Graph::editing() const { return impl->editing; }
Scope Graph::scope() const { return Scope(identity,impl->current); }
bool Graph::alive(Scope s) const { return s.owner.lock()==identity && impl->domains.contains(s.id); }
bool Graph::within(Scope child, Scope parent) const {
    return alive(child) && alive(parent) && impl->within(child.id,parent.id);
}
void Graph::requireScope(Scope s) const {
    if (!alive(s)) throw std::invalid_argument("foreign or expired scope");
}
std::string Graph::qualify(const std::string& name) const {
    return impl->domains.at(impl->current).path + name;
}
void Graph::requireVisible(Id s) const {
    if (impl->slots[s].visible != impl->current && impl->nodes[impl->slots[s].node].owner != impl->current)
        throw std::invalid_argument("private slot: " + impl->path(s));
}
void Graph::exposeSlot(Slot slot) {
    impl->editable();
    auto s = check(slot);
    requireVisible(s);
    if (!impl->current) throw std::logic_error("no module boundary");
    impl->slots[s].visible = impl->domains.at(impl->current).parent;
}
Scope Graph::enter(std::string key) {
    impl->editable();
    if (key.empty() || key.find('/') != std::string::npos) throw std::invalid_argument("invalid module key");
    auto path = qualify(key) + "/";
    for (auto& [id,d] : impl->domains)
        if (path == d.path) throw std::invalid_argument("duplicate module key: " + key);
    auto id = jobs->nextScope++;
    impl->domains.emplace(id,Impl::Domain{impl->current,path});
    impl->current = id;
    return scope();
}
void Graph::leave() { impl->current = impl->domains.at(impl->current).parent; }
void Graph::buildModule(std::string key, const std::function<void(Scope)>& build) {
    auto saved = impl;
    impl = std::make_shared<Impl>(*saved);
    try {
        build(enter(std::move(key)));
        leave();
    } catch (...) { impl = saved; throw; }
}
void Graph::disconnectInternal(Id i) {
    auto& g = *impl;
    auto& w = g.wires.at(i);
    std::erase(g.slots[w.src].outgoing,i);
    g.slots[w.dst].incoming.reset();
    g.disconnected.insert(w.dst);
    g.added.erase(i);
    g.wireIndex.erase(w.serial);
    g.freeWires.push_back(i);
    std::erase_if(g.deferred,[&](auto& m){ return m.via == i; });
}
void Graph::disconnect(Id serial) {
    impl->editable();
    auto it = impl->wireIndex.find(serial);
    if (it == impl->wireIndex.end()) throw std::invalid_argument("unknown wire");
    auto& wire = impl->wires[it->second];
    requireVisible(wire.src);
    requireVisible(wire.dst);
    disconnectInternal(it->second);
}
void Graph::unmount(Scope sc) {
    impl->editable();
    if (!impl->editing) throw std::logic_error("unmount requires an edit");
    requireScope(sc);
    auto& g = *impl;
    if (!sc.id || g.domains.at(sc.id).parent != g.current)
        throw std::invalid_argument("not a child scope");
    g.ranked = false;
    std::set<Id> removed;
    for (auto& [id,d] : g.domains) if (g.within(id,sc.id)) removed.insert(id);
    for (auto& n : g.nodes) if (n.live && removed.contains(n.owner)) {
        for (Id i=n.first; i<=n.out; ++i) {
            auto& slot = g.slots[i];
            if (slot.incoming) disconnectInternal(*slot.incoming);
            while (!slot.outgoing.empty()) disconnectInternal(slot.outgoing.back());
            slot.committed.reset();
            slot.token.reset();
        }
        g.keys.erase(n.key);
        n.key.clear();
        n.eval = {};
        n.live = false;
        g.freeNodes[n.out-n.first+1].push_back(g.slots[n.out].node);
    }
    auto dead = [&](auto& m){ return !g.slots[m.slot].token || removed.contains(m.origin); };
    std::erase_if(g.external,dead);
    std::erase_if(g.deferred,dead);
    for (auto id : removed) g.domains.erase(id);
}
void Graph::edit(const std::function<void()>& changes) { transaction(changes,false); }
void Graph::transaction(const std::function<void()>& changes, bool preview) {
    validate();
    if (impl->busy) throw std::logic_error("editing a running graph");
    auto saved = impl;
    auto nextSerial = jobs->nextWire;
    impl = std::make_shared<Impl>(*saved);
    impl->sealed = false;
    impl->editing = true;
    try {
        changes();
        Impl::Guard guard(*impl);
        if (recording() && !preview) {
            for (auto& slot : impl->slots)
                if (slot.token && (slot.node >= saved->nodes.size() ||
                    impl->nodes[slot.node].out >= saved->slots.size() ||
                    saved->slots[impl->nodes[slot.node].out].token != impl->slots[impl->nodes[slot.node].out].token))
                    throw std::invalid_argument("cannot record arbitrary new node factories");
            for (auto& [id,d] : impl->domains)
                if (!saved->domains.contains(id)) throw std::invalid_argument("cannot record new module factories");
        }
        Impl::Batch(*impl).initialize();
        impl->sealed = true;
        impl->editing = false;
        ++impl->revision;
        if (recording() && !preview) note("edit",[&](std::string& line) {
            for (auto& [id,d] : saved->domains)
                if (!impl->domains.contains(id) && !d.parent) line+=" remove "+std::to_string(id);
            for (auto& wire : saved->wires) {
                if (!saved->wireIndex.contains(wire.serial) || impl->wireIndex.contains(wire.serial)) continue;
                if (!impl->slots[wire.src].token || !impl->slots[wire.dst].token) continue;
                line+=" cut";
                detail::appendField(line,saved->path(wire.dst));
            }
            std::map<Id,Impl::Wire> ordered;
            for (auto& wire : impl->wires)
                if (impl->wireIndex.contains(wire.serial) && !saved->wireIndex.contains(wire.serial))
                    ordered.emplace(wire.serial,wire);
            for (auto& [serial,w] : ordered) {
                line+=" link "+std::to_string(serial);
                detail::appendField(line,impl->path(w.src));
                detail::appendField(line,impl->path(w.dst));
                line+=" "+std::to_string(int(w.policy));
            }
            line+=" end";
        });
    } catch (...) {
        impl = saved;
        if (preview) jobs->nextWire = nextSerial;
        throw;
    }
    if (preview) { impl = saved; jobs->nextWire = nextSerial; return; }
    Impl::Guard guard(*impl);
    for (auto& task : jobs->tasks)
        if (!alive(task->scope)) task->worker.request_stop();
}

std::stop_source Graph::launch(Scope owner, Slot dest, std::function<Any(std::stop_token)> work) {
    return launch(owner,dest,std::move(work),{});
}
std::stop_source Graph::launch(Scope owner, Slot dest, std::function<Any(std::stop_token)> work,
                               std::optional<Slot> failure) {
    if (replaying) throw std::logic_error("async task during replay");
    requireScope(owner);
    auto validateTarget=[&](Slot target) {
        auto id=check(target);
        requireVisible(id);
        const auto& node=impl->nodes[impl->slots[id].node];
        if (impl->busy || node.op!=Op::Source || (node.owner!=owner.id && node.owner!=0))
            throw std::invalid_argument("invalid task destination");
    };
    validateTarget(dest);
    if (failure) validateTarget(*failure);
    validate();
    auto task = std::make_unique<Jobs::Task>(owner,dest);
    task->failure=failure;
    task->horizon = jobs->nextWire;
    task->worker = std::jthread([t=task.get(),work=std::move(work)](std::stop_token stop) {
        try { t->result = work(stop); }
        catch (...) { t->error = std::current_exception(); }
        t->ready.store(true);
    });
    auto cancel = task->worker.get_stop_source();
    jobs->tasks.push_back(std::move(task));
    return cancel;
}
bool Graph::runningTasks() const { return !jobs->tasks.empty(); }
void Graph::collect() {
    for (auto it=jobs->tasks.begin(); it!=jobs->tasks.end();) {
        if (!(*it)->ready.load()) { ++it; continue; }
        auto t = std::move(*it);
        it = jobs->tasks.erase(it);
        if (!alive(t->scope) || t->worker.get_stop_token().stop_requested()) continue;
        if (t->error) {
            if (!t->failure) std::rethrow_exception(t->error);
            t->destination=*t->failure;
            t->result=Unit{};
        }
        if (recording()) noteSource(check(t->destination),t->result,t->scope.id,t->horizon);
        impl->external.push_back({check(t->destination),std::move(t->result),{},t->horizon,t->scope.id});
    }
}

namespace {
std::string_view typeName(std::type_index t) {
    if (t==typeid(Unit)) return "unit";
    if (t==typeid(std::int64_t)) return "i64";
    if (t==typeid(int)) return "i32";
    if (t==typeid(bool)) return "bool";
    if (t==typeid(float)) return "f32";
    if (t==typeid(double)) return "f64";
    if (t==typeid(std::string)) return "utf8";
    if (t==typeid(ListModel)) return "list";
    if (t==typeid(TextEdit)) return "text-edit";
    return "opaque";
}
std::string encode(const std::any& a) {
    if (!a.has_value() || a.type()==typeid(Unit)) return {};
    if (auto p=std::any_cast<std::int64_t>(&a)) return std::to_string(*p);
    if (auto p=std::any_cast<int>(&a)) return std::to_string(*p);
    if (auto p=std::any_cast<bool>(&a)) return *p ? "1" : "0";
    if (auto rows=std::any_cast<ListModel>(&a)) {
        std::string data;
        for (std::size_t i=0; i<rows->size(); ++i) {
            auto& item = rows->at(i);
            data+=std::to_string(item.key);
            detail::appendField(data,item.label,detail::maxFieldSize);
        }
        return data;
    }
    auto s = detail::output();
    if (auto p=std::any_cast<float>(&a)) s<<*p;
    else if (auto p=std::any_cast<double>(&a)) s<<*p;
    else throw std::invalid_argument("unsupported recording payload");
    return s.str();
}
// Keep classic-locale formatted extraction for numbers and flags. Commands
// and length-prefixed fields can be sliced directly from the same cursor.
class RecordingReader final : private std::streambuf {
    std::string_view rest;
    int_type underflow() override {
        return rest.empty() ? traits_type::eof() : traits_type::to_int_type(rest.front());
    }
    int_type uflow() override {
        auto c=underflow();
        if (!rest.empty()) rest.remove_prefix(1);
        return c;
    }
public:
    std::istream in;
    explicit RecordingReader(std::string_view bytes):rest(bytes),in(this) {
        in.imbue(std::locale::classic());
    }
    std::string_view word() {
        constexpr std::string_view spaces=" \t\n\r\f\v";
        auto start=rest.find_first_not_of(spaces);
        if (start==rest.npos) return {};
        rest.remove_prefix(start);
        auto token=rest.substr(0,rest.find_first_of(spaces));
        rest.remove_prefix(token.size());
        return token;
    }
    std::string_view field() {
        std::size_t n;
        if (!(in>>n) || n>detail::maxFieldSize || in.get()!=':')
            throw std::invalid_argument("invalid recording field");
        if (n>rest.size()) throw std::invalid_argument("truncated recording");
        auto value=rest.substr(0,n);
        rest.remove_prefix(n);
        return value;
    }
};

template<class T> T numeric(std::string_view s) {
    T v{};
    auto [end,ec] = std::from_chars(s.data(),s.data()+s.size(),v);
    if (ec != std::errc() || end!=s.data()+s.size() || !std::isfinite(v))
        throw std::invalid_argument("bad recording number");
    return v;
}
std::any decode(std::type_index t,std::string_view s) {
    if (t==typeid(Unit) && s.empty()) return Unit{};
    if (t==typeid(std::int64_t)) return numeric<std::int64_t>(s);
    if (t==typeid(int)) return numeric<int>(s);
    if (t==typeid(bool) && (s=="1" || s=="0")) return s=="1";
    if (t==typeid(float)) return numeric<float>(s);
    if (t==typeid(double)) return numeric<double>(s);
    if (t==typeid(std::string)) return std::string(s);
    if (t==typeid(ListModel)) {
        RecordingReader reader(s);
        auto& in=reader.in;
        std::vector<ListItem> items;
        while (in.peek()!=std::char_traits<char>::eof()) {
            std::int64_t key;
            if (!(in>>key) || !std::in_range<std::uint32_t>(key) || in.get()!=' ')
                throw std::invalid_argument("bad recorded list key");
            items.push_back({std::uint32_t(key),std::string(reader.field())});
        }
        return ListModel(std::move(items));
    }
    throw std::invalid_argument("unsupported recording payload");
}
}
std::string Graph::inspect(bool values) const {
    std::string json;
    detail::JsonOutput::append(json,[&](auto& out){ writeGraph(out,values); });
    return json;
}
void Graph::writeGraph(detail::JsonOutput& out,bool values) const {
    auto& g = *impl;
    if (g.busy || g.editing) throw std::logic_error("inspection requires a safe point");
    constexpr const char* names[] = {"source","map","fold","merge","effect","filterMap","delay","delayEvent","changes","resetFold","filterMapWith"};
    using quote = detail::JsonQuote;
    out << "{\"version\":1,\"frame\":" << g.frame << ",\"revision\":" << g.revision
        << ",\"queued\":" << g.external.size()+g.deferred.size() << ",\"nodes\":[";
    bool first=true;
    for (auto& n:g.nodes) if (n.live) {
        if (!first) out<<',';
        first=false;
        out << "{\"key\":" << quote(n.key) << ",\"op\":" << quote(names[int(n.op)])
            << ",\"scope\":" << quote(g.domains.at(n.owner).path)
            << ",\"rank\":" << n.rank << ",\"slots\":[";
        for (Id i=n.first;i<=n.out;++i) {
            if (i==n.out && n.op==Op::Effect) break;
            auto& s=g.slots[i];
            if (i!=n.first) out<<',';
            out << "{\"path\":" << quote(g.path(i)) << ",\"dir\":" << quote(i==n.out?"out":"in")
                << ",\"kind\":" << quote(s.spec.kind==Kind::Event?"event":"value")
                << ",\"type\":" << quote(typeName(s.spec.type)) << ",\"public\":" << (!s.visible?"true":"false")
                << ",\"version\":" << s.version << ",\"changed\":" << s.changedAt;
            if (values && s.committed.has_value() && typeName(s.spec.type)!="opaque") {
                // Inspection never traverses off-screen items.
                if (auto list=std::any_cast<ListModel>(&s.committed))
                    out << ",\"size\":" << list->size();
                else if (auto text=std::any_cast<std::string>(&s.committed))
                    out << ",\"value\":" << quote(*text);
                else out << ",\"value\":" << quote(encode(s.committed));
            }
            out << '}';
        }
        out << "]}";
    }
    out << "],\"wires\":[";
    std::unordered_map<Id,Id> queued;
    for (auto& m:g.deferred) if (m.via) ++queued[*m.via];
    first=true;
    for (Id i=0;i<g.wires.size();++i) {
        auto& w=g.wires[i];
        if (!g.wireIndex.contains(w.serial)) continue;
        if (!first) out<<',';
        first=false;
        out << "{\"id\":" << w.serial << ",\"from\":" << quote(g.path(w.src))
            << ",\"to\":" << quote(g.path(w.dst)) << ",\"policy\":" << int(w.policy)
            << ",\"pending\":" << queued[i] << '}';
    }
    out << "],\"trace\":[";
    first=true;
    for (auto& d:g.trace) {
        if (!first) out<<',';
        first=false;
        out << d.wire;
    }
    out << "]}";
}
Id Graph::lookup(std::string_view path) const {
    for (auto& n:impl->nodes) if (n.live)
        for (Id i=n.first; i<=n.out; ++i)
            if (impl->path(i)==path && !(n.op==Op::Effect && i==n.out)) return i;
    throw std::invalid_argument("unknown endpoint: "+std::string(path));
}
Id Graph::rewire(std::uint64_t revision,Id serial,const std::string& path,Policy policy,bool preview) {
    if (revision!=impl->revision) throw std::invalid_argument("stale graph revision");
    auto it=impl->wireIndex.find(serial);
    if (it==impl->wireIndex.end()) throw std::invalid_argument("unknown wire");
    auto dst=handle(impl->wires[it->second].dst);
    auto src=handle(lookup(path));
    Id result=0;
    transaction([&]{disconnect(serial); result=wireDynamic(src,dst,policy);},preview);
    return preview ? serial : result;
}

bool Graph::recording() const { return jobs->recording; }
void Graph::note(std::string command,const std::function<void(std::string&)>& append) {
    if (!recording() || jobs->recordingError) return;
    auto& tape=jobs->tape;
    if (!jobs->payloads) {
        tape+=std::to_string(impl->frame)+" "+command.substr(0,command.find(' '))+"\n";
        return;
    }
    // Serialize directly into the tape. A rejected input must leave the
    // previous commands intact, even if part of its payload was written.
    auto checkpoint=tape.size();
    try {
        tape+=command;
        if (append) append(tape);
        if (tape.size()>=detail::maxTapeSize) throw detail::RecordingLimit{detail::maxTapeSize};
        tape+='\n';
    } catch (const detail::RecordingLimit&) {
        jobs->recordingError=std::current_exception();
        std::string{}.swap(tape);
    } catch (...) {
        tape.resize(checkpoint);
        throw;
    }
}
void Graph::noteSource(Id s,const Any& a,std::uint64_t origin,Id horizon) {
    note("input",[&](std::string& tape) {
        // Validate the value first. A nearly full tape must not turn a bad
        // payload into a size error and let the graph accept the input.
        auto append=[&](std::string_view payload) {
            tape+=" "+std::to_string(origin)+" "+std::to_string(horizon);
            detail::appendField(tape,impl->path(s));
            detail::appendField(tape,payload);
        };
        if (auto text=std::any_cast<std::string>(&a)) append(*text);
        else {
            auto data=encode(a);
            // ListModel already enforces unique keys. Rebuilding the model
            // just to validate a write would duplicate every row and index.
            if (a.type()!=typeid(ListModel)) (void)decode(a.type(),data);
            append(data);
        }
    });
}
std::string Graph::modelChecks() const {
    // FNV-1a 64 detects accidental changes to trusted inputs. Use fixed-width
    // little-endian fields, never native object bytes or implementation hashes.
    auto checksum=[](const ListModel& model) {
        std::uint64_t hash=14695981039346656037ULL;
        auto byte=[&](unsigned char b){ hash=(hash^b)*1099511628211ULL; };
        auto number=[&](std::uint64_t value,int width){
            for (int i=0;i<width;++i) {
                byte(static_cast<unsigned char>(value));
                value>>=8;
            }
        };
        number(model.size(),8);
        for (std::size_t i=0;i<model.size();++i) {
            const auto& row=model.at(i);
            number(row.key,4);
            number(row.label.size(),8);
            for (unsigned char b:row.label) byte(b);
        }
        return hash;
    };
    // The initial model is often shared by a source, filter and viewport.
    // Scan each distinct snapshot once, only on payload recording and replay.
    std::unordered_map<const void*,std::uint64_t> seen;
    auto checks=detail::output();
    checks<<std::hex<<std::setfill('0');
    for (auto& n:impl->nodes) if (n.live) {
        if (auto list=std::any_cast<ListModel>(&impl->slots[n.out].committed)) {
            auto [it,fresh]=seen.try_emplace(list->identity().get());
            if (fresh) it->second=checksum(*list);
            checks<<std::setw(16)<<it->second;
            if (checks.view().size()>detail::maxFieldSize) throw detail::RecordingLimit{};
        }
    }
    return checks.str();
}
void Graph::record(bool payloads) {
    validate();
    if (recording() || replaying || impl->frame || impl->revision || impl->busy || !impl->external.empty())
        throw std::logic_error("start recording on a fresh idle graph");
    if (payloads) {
        auto checks=modelChecks();
        std::string tape=checks.empty() ? "TESSEL/1" : "TESSEL/2";
        detail::appendJsonField(tape,[&](auto& out){ writeGraph(out,true); });
        if (!checks.empty()) detail::appendField(tape,checks);
        tape+='\n';
        jobs->tape=std::move(tape);
    } else jobs->tape="TESSEL/METADATA/1\n";
    jobs->recordingError=nullptr;
    jobs->payloads=payloads;
    jobs->recording=true;
}
std::string Graph::stopRecording() {
    if (!recording() || impl->editing || impl->busy) throw std::logic_error("no active recording at safe point");
    note("finish");
    jobs->recording=false;
    if (jobs->recordingError) std::rethrow_exception(std::exchange(jobs->recordingError,nullptr));
    return std::move(jobs->tape);
}

void Graph::replay(const std::string& tape,Column* ui) {
    replayBytes(tape,ui);
}
void Graph::replayBytes(std::string_view tape,Column* ui) {
    validate();
    if (impl->busy || jobs->dispatching || replaying || recording() || impl->frame || impl->revision ||
        !impl->external.empty() || runningTasks() || (ui && &ui->graph()!=this))
        throw std::logic_error("replay requires a fresh idle graph");
    if (tape.size()>detail::maxTapeSize) throw std::invalid_argument("recording too large");
    auto saved = impl;
    auto serial = jobs->nextWire;
    impl = std::make_shared<Impl>(*saved);
    try {
        if (ui) ui->withRows([&]{ play(tape,ui); });
        else play(tape,nullptr);
    } catch (...) {
        impl=saved;
        jobs->nextWire=serial;
        throw;
    }
}
void Graph::play(std::string_view tape,Column* ui) {
    RecordingReader reader(tape);
    auto& in=reader.in;
    auto version=reader.word();
    if ((version!="TESSEL/1" && version!="TESSEL/2") ||
        !detail::JsonOutput::matches(reader.field(),[&](auto& out){ writeGraph(out,true); }))
        throw std::invalid_argument("recording version or initial graph mismatch");
    if (version=="TESSEL/2") {
        auto checks=reader.field();
        if (checks.empty() || checks!=modelChecks())
            throw std::invalid_argument("initial list contents or order mismatch");
    }
    struct Guard { bool& value; ~Guard(){value=false;} } guard{replaying};
    replaying=true;
    auto require=[](bool ok){ if (!ok) throw std::invalid_argument("bad recording command"); };
    for (auto op=reader.word(); !op.empty(); op=reader.word()) {
        if (op=="finish") {
            require(reader.word().empty());
            return;
        }
        if (op=="tick") tick();
        else if (op=="discard") discardInputs();
        else if (op=="input") {
            std::uint64_t origin;
            Id cutoff;
            require(bool(in>>origin>>cutoff) && impl->domains.contains(origin));
            auto id=lookup(reader.field());
            auto& s=impl->slots[id];
            require(!s.visible && impl->nodes[s.node].op==Op::Source);
            impl->external.push_back({id,decode(s.spec.type,reader.field()),{},std::min(cutoff,jobs->nextWire),origin});
        } else if (op=="edit") {
            edit([&]{
                for (auto editOp=reader.word(); !editOp.empty(); editOp=reader.word()) {
                    if (editOp=="end") return;
                    if (editOp=="remove") {
                        std::uint64_t id;
                        require(bool(in>>id));
                        unmount(Scope(identity,id));
                    } else if (editOp=="cut") {
                        auto w=impl->slots[lookup(reader.field())].incoming;
                        require(w.has_value());
                        disconnect(impl->wires[*w].serial);
                    } else if (editOp=="link") {
                        Id serial;
                        require(bool(in>>serial) && serial>=jobs->nextWire && serial<std::numeric_limits<Id>::max());
                        jobs->nextWire=serial;
                        auto src=handle(lookup(reader.field()));
                        auto dst=handle(lookup(reader.field()));
                        int policy;
                        require(bool(in>>policy) && policy>=0 && policy<=2);
                        wireDynamic(src,dst,Policy(policy));
                    } else require(false);
                }
                require(false);
            });
        } else {
            require(ui!=nullptr);
            if (op=="route") {
                int k; Input e{};
                require(bool(in>>k>>e.x>>e.y>>e.shift>>e.repeat) && k>=0 && k<=int(InputKind::Forward)
                        && std::isfinite(e.x) && std::isfinite(e.y));
                e.kind=InputKind(k);
                if (e.kind==InputKind::Scroll) require(bool(in>>e.lines));
                ui->route(e);
            } else if (op=="text") {
                int k;
                TextEdit e{};
                require(bool(in>>k>>e.start>>e.length>>e.extend) && k>=0 && k<=int(EditKind::Redo));
                e.kind=EditKind(k);
                e.text=reader.field();
                require(ui->editText(std::move(e)));
            } else if (op=="view") {
                int width,height;
                require(bool(in>>width>>height) && width>=0 && height>=0);
                ui->display(width,height,std::string(reader.field()));
                require(detail::JsonOutput::matches(reader.field(),[&](auto& out){ ui->writeRows(out,true); }));
            } else if (op=="pop") ui->popFocus();
            else if (op=="push" || op=="invoke" || op=="focus") {
                std::uint64_t id;
                require(bool(in>>id));
                if (op=="push") ui->pushFocus(Scope(identity,id));
                else require(op=="invoke" ? ui->invoke(id) : ui->focus(id));
            } else require(false);
        }
    }
    throw std::invalid_argument("truncated recording");
}
}
