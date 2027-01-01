#pragma once
#include <any>
#include <concepts>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <typeindex>
#include <type_traits>
#include <utility>
#include <vector>

namespace tessel {
struct Unit { bool operator==(const Unit&) const = default; };
enum class Policy { Immediate, Batched, Deferred };
enum class Kind { Value, Event };
enum class Direction { In, Out };

namespace detail { class JsonOutput; }
class Graph;
class Column;
class Scope {
    friend class Graph;
    std::weak_ptr<void> owner;
    std::uint64_t id = 0;
    Scope(const std::shared_ptr<void>& graph, std::uint64_t n) : owner(graph), id(n) {}
public:
    std::uint64_t generation() const { return id; }
};
template<class Ports> struct Instance {
    Scope scope;
    Ports ports;
};

class Slot {
    friend class Graph;
    std::weak_ptr<void> owner;
    std::size_t id;
    Slot(const std::shared_ptr<void>& g, std::size_t index) : owner(g), id(index) {}
};

template<class T, Kind K, Direction D>
class Port {
    friend class Graph;
    Slot slot;
    explicit Port(Slot s) : slot(s) {}
public:
    Slot erase() const { return slot; }
};
template<class T> using ValueIn = Port<T, Kind::Value, Direction::In>;
template<class T> using ValueOut = Port<T, Kind::Value, Direction::Out>;
template<class T> using EventIn = Port<T, Kind::Event, Direction::In>;
template<class T> using EventOut = Port<T, Kind::Event, Direction::Out>;

template<class I, class O> struct Unary { I in; O out; };
template<class A, class B, class O> struct Binary { A left; B right; O out; };
template<class E, class T> struct Fold { EventIn<E> in; ValueOut<T> value; };
template<class C, class E, class T> struct ResetFold { ValueIn<C> reset; EventIn<E> in; ValueOut<T> value; };
struct Counter { EventIn<Unit> inc; ValueOut<std::int64_t> value; };

struct Delivery {
    std::uint64_t frame;
    std::size_t wire;
    std::string from, to;
    Policy policy;
};

struct GraphStats {
    std::size_t nodes, slots, wires, scopes, queued;
    // Last validation/edit and last committed batch, respectively.
    std::size_t planBuilds, planVisits, computations;
};

// Single writer. validate() initializes values and seals topology.
// Only source outputs accept set/emit. read() observes committed snapshots.
class Graph {
    enum class Op { Source, Compute, Fold, Relay, Effect, FilterMap, Delay, DelayEvent, Changes, ResetFold, FilterMapWith };
    using Any = std::any;
    using Eval = std::function<Any(const Any&, const Any&)>;
    using Equal = bool (*)(const Any&, const Any&);
    template<class T> static constexpr bool payload =
        std::copy_constructible<T> && std::same_as<T, std::decay_t<T>> && !std::same_as<T, Any>;
    struct Spec { std::string name; Kind kind; std::type_index type; Equal equal; };
    template<class T> static Spec value(std::string name) {
        static_assert(payload<T> && std::equality_comparable<T>);
        return {std::move(name), Kind::Value, typeid(T), [](const Any& a, const Any& b) {
            return bool(std::any_cast<const T&>(a) == std::any_cast<const T&>(b));
        }};
    }
    template<class T> static Spec event(std::string name) {
        static_assert(payload<T>);
        return {std::move(name), Kind::Event, typeid(T), nullptr};
    }
    template<class T> static const T& as(const Any& a) { return std::any_cast<const T&>(a); }
    friend class Column;
    struct Jobs;
    std::unique_ptr<Jobs> jobs;
    std::shared_ptr<void> identity;
    struct Impl;
    std::shared_ptr<Impl> impl;
    std::size_t add(std::string, Op, std::vector<Spec>, Any = {}, Eval = {});
    template<class P> P port(std::size_t i) { return P(handle(i)); }
    Slot handle(std::size_t) const;
    std::size_t check(Slot) const;
    void requireVisible(std::size_t) const;
    Scope enter(std::string);
    void leave();
    void exposeSlot(Slot);
    std::stop_source launch(Scope, Slot, std::function<Any(std::stop_token)>);
    std::stop_source launch(Scope, Slot, std::function<Any(std::stop_token)>, std::optional<Slot> failure);
    void collect();
    void writeGraph(detail::JsonOutput&, bool values) const;
    void note(std::string, const std::function<void(std::string&)>& append = {});
    void noteSource(std::size_t, const Any&, std::uint64_t origin, std::size_t horizon);
    std::string modelChecks() const;
    void play(std::string_view,Column*);
    std::size_t lookup(std::string_view) const;
    void transaction(const std::function<void()>&, bool preview);
    bool replaying = false;
    void buildModule(std::string, const std::function<void(Scope)>&);
    void disconnectInternal(std::size_t);
    void requireScope(Scope) const;
    void project(const std::function<void()>&);
    const Any& internalRead(Slot) const;
    std::uint64_t internalChangedAt(Slot) const;
    Any previewFold(Slot source, Slot state) const;
    void internalSend(Slot, Any);
    bool deferredAt(Slot source, Slot receiver) const;
    void enqueue(Slot, Any);
    const Any& snapshot(Slot) const;
public:
    Graph();
    ~Graph();
    Scope scope() const;
    bool alive(Scope) const;
    bool within(Scope child, Scope ancestor) const;
    std::string qualify(const std::string&) const;
    std::uint64_t revision() const;
    bool editing() const;
    // The builder is a factory. Each invocation allocates fresh nodes and state.
    template<class Factory> auto mount(std::string key, Factory factory) {
        using Result = Instance<std::invoke_result_t<Factory,Graph&>>;
        std::optional<Result> result;
        buildModule(std::move(key), [&](Scope sc) {
            result.emplace(Result{sc, factory(*this)});
        });
        return std::move(*result);
    }
    template<class T, Kind K, Direction D> auto expose(Port<T,K,D> port) {
        exposeSlot(port.erase());
        return port;
    }
    // Synchronous single-writer transaction. Throw to abort the entire edit.
    void edit(const std::function<void()>& changes);
    void disconnect(std::size_t wire);
    void unmount(Scope);
    template<class T, class F>
    std::stop_source async(Scope owner, EventOut<T> destination, F work) {
        return launch(owner, destination.erase(), [work=std::move(work)](std::stop_token stop) -> Any {
            return T(work(stop));
        });
    }
    // Route worker exceptions to an explicit event. No exception text or path
    // crosses the boundary. Cancellation suppresses both destinations.
    template<class T, class F>
    std::stop_source async(Scope owner, EventOut<T> destination, EventOut<Unit> failure, F work) {
        return launch(owner, destination.erase(), [work=std::move(work)](std::stop_token stop) -> Any {
            return T(work(stop));
        },failure.erase());
    }
    bool runningTasks() const;
    Graph(const Graph&) = delete;
    Graph& operator=(const Graph&) = delete;

    template<class T> ValueOut<T> source(std::string key, T initial) {
        return port<ValueOut<T>>(add(std::move(key), Op::Source, {value<T>("out")}, std::move(initial)));
    }
    template<class E = Unit> EventOut<E> events(std::string key) {
        return port<EventOut<E>>(add(std::move(key), Op::Source, {event<E>("out")}));
    }
    template<class A, class B, class F>
    Unary<ValueIn<A>, ValueOut<B>> map(std::string key, F f) {
        auto i = add(std::move(key), Op::Compute, {value<A>("in"), value<B>("out")}, {},
            [f](const Any& a, const Any&) -> Any { return B(f(as<A>(a))); });
        return {port<ValueIn<A>>(i), port<ValueOut<B>>(i+1)};
    }
    template<class A, class B, class C, class F>
    Binary<ValueIn<A>, ValueIn<B>, ValueOut<C>> combine(std::string key, F f) {
        auto i = add(std::move(key), Op::Compute,
            {value<A>("left"), value<B>("right"), value<C>("out")}, {},
            [f](const Any& a, const Any& b) -> Any { return C(f(as<A>(a), as<B>(b))); });
        return {port<ValueIn<A>>(i), port<ValueIn<B>>(i+1), port<ValueOut<C>>(i+2)};
    }
    template<class E, class T, class F>
    Fold<E,T> fold(std::string key, T initial, F reduce) {
        auto i = add(std::move(key), Op::Fold, {event<E>("in"), value<T>("value")}, std::move(initial),
            [reduce](const Any& state, const Any& e) -> Any { return T(reduce(as<T>(state), as<E>(e))); });
        return {port<EventIn<E>>(i), port<ValueOut<T>>(i+1)};
    }
    // Initialize from a value input and reinitialize whenever that value changes.
    // Between resets each event reduces the current state in delivery order.
    template<class C, class E, class T, class Init, class Reduce>
    ResetFold<C,E,T> resetFold(std::string key, Init init, Reduce reduce) {
        auto i=add(std::move(key), Op::ResetFold, {value<C>("reset"), event<E>("in"), value<T>("value")}, {},
            [init=std::move(init),reduce=std::move(reduce)](const Any& a,const Any& e) -> Any {
                if (!e.has_value()) return T(init(as<C>(a)));
                return T(reduce(as<T>(a),as<E>(e)));
            });
        return {port<ValueIn<C>>(i),port<EventIn<E>>(i+1),port<ValueOut<T>>(i+2)};
    }
    Counter counter(std::string key, std::int64_t initial = 0) {
        auto c = fold<Unit>(std::move(key), initial, [](std::int64_t n, Unit) {
            if (n == std::numeric_limits<std::int64_t>::max()) throw std::overflow_error("counter overflow");
            return n + 1;
        });
        return {c.in, c.value};
    }
    // Effects consume an explicit event input after a successful commit.
    // Their writes become input to a subsequent tick, never the current batch.
    template<class E, class F> EventIn<E> effect(std::string key, F apply) {
        auto i = add(std::move(key), Op::Effect, {event<E>("in"), event<Unit>("reserved")}, {},
            [apply](const Any& a, const Any&) -> Any { apply(as<E>(a)); return {}; });
        return port<EventIn<E>>(i);
    }
    // One incoming event produces zero or one outgoing events. No stored value.
    template<class A, class B, class F>
    Unary<EventIn<A>, EventOut<B>> filterMap(std::string key, F f) {
        auto i = add(std::move(key), Op::FilterMap, {event<A>("in"), event<B>("out")}, {},
            [f](const Any& a, const Any&) -> Any {
                std::optional<B> result = f(as<A>(a));
                return result ? Any(std::move(*result)) : Any{};
            });
        return {port<EventIn<A>>(i), port<EventOut<B>>(i+1)};
    }
    // Only an event triggers evaluation. It samples the value already delivered
    // to the left input, including any Immediate updates in this transaction.
    template<class V, class E, class R, class F>
    Binary<ValueIn<V>, EventIn<E>, EventOut<R>> filterMapWith(std::string key, F f) {
        auto i = add(std::move(key), Op::FilterMapWith, {value<V>("value"), event<E>("in"), event<R>("out")}, {},
            [f](const Any& value, const Any& event) -> Any {
                std::optional<R> result = f(as<V>(value), as<E>(event));
                return result ? Any(std::move(*result)) : Any{};
            });
        return {port<ValueIn<V>>(i), port<EventIn<E>>(i+1), port<EventOut<R>>(i+2)};
    }
    template<class E> Binary<EventIn<E>, EventIn<E>, EventOut<E>> merge(std::string key) {
        auto i = add(std::move(key), Op::Relay, {event<E>("left"), event<E>("right"), event<E>("out")});
        return {port<EventIn<E>>(i), port<EventIn<E>>(i+1), port<EventOut<E>>(i+2)};
    }
    template<class T> Unary<ValueIn<T>, ValueOut<T>> delay(std::string key, T initial) {
        auto i = add(std::move(key), Op::Delay, {value<T>("in"), value<T>("out")}, std::move(initial));
        return {port<ValueIn<T>>(i), port<ValueOut<T>>(i+1)};
    }
    template<class E> Unary<EventIn<E>, EventOut<E>> delayEvent(std::string key) {
        auto i = add(std::move(key), Op::DelayEvent, {event<E>("in"), event<E>("out")});
        return {port<EventIn<E>>(i), port<EventOut<E>>(i+1)};
    }
    template<class T> Unary<ValueIn<T>, EventOut<T>> changes(std::string key) {
        auto i = add(std::move(key), Op::Changes, {value<T>("in"), event<T>("out")});
        return {port<ValueIn<T>>(i), port<EventOut<T>>(i+1)};
    }

    template<class T, Kind K>
    std::size_t wire(Port<T,K,Direction::Out> src, Port<T,K,Direction::In> dst, Policy p = Policy::Batched) {
        return wireDynamic(src.erase(), dst.erase(), p);
    }
    std::size_t wireDynamic(Slot, Slot, Policy = Policy::Batched);
    template<class T> void set(ValueOut<T> src, std::type_identity_t<T> v) { enqueue(src.erase(), std::move(v)); }
    template<class T> void emit(EventOut<T> src, std::type_identity_t<T> e = {}) { enqueue(src.erase(), std::move(e)); }
    template<class T, Direction D> T read(Port<T,Kind::Value,D> s) const { return as<T>(snapshot(s.erase())); }
    void validate();
    void tick();
    void discardInputs(); // drops only external input, preserving clocked feedback
    bool pending() const;
    std::uint64_t frame() const;
    GraphStats stats() const;
    const std::vector<Delivery>& trace() const;

    // Explicit opt-in for payloads. Metadata-only logs cannot be replayed.
    std::string inspect(bool values = false) const;
    // An oversized graph header fails before activation. Once recording,
    // size limits are reported at stop without interrupting graph input.
    void record(bool payloads = false);
    bool recording() const;
    std::string stopRecording();
    // Replay is synchronous. Keep the input alive and unchanged until return.
    void replay(const std::string&, Column* view = nullptr);
    void replayBytes(std::string_view, Column* view = nullptr);
    std::size_t rewire(std::uint64_t expectedRevision, std::size_t wire,
                       const std::string& sourcePath, Policy, bool preview = false);
};
}
