#pragma once
#include "fast_internal.hpp"
#include "layers.hpp"

namespace tessel::fast::internal {
using States=std::map<std::string,ValueOut<Index>>;
using Captions=std::map<std::string,ValueOut<std::string>>;

struct Navigation {
    std::optional<EventOut<Index>> request;
    std::optional<ValueOut<detail::LayerStack>> stack;
    void build(const Program&,Column&,States&,EventOut<Index>);
};

struct Inbox {
    std::vector<Notification> items; // newest first
    Index serial=0;
    std::size_t pending=0;
    Index current() const { return pending ? serial-Index(pending)+1 : 0; }
    bool operator==(const Inbox&) const = default;
};
struct Notifications {
    std::optional<EventOut<std::string>> post;
    std::optional<EventOut<Index>> expire;
    std::optional<ValueOut<Inbox>> inbox;
    std::optional<ValueOut<Index>> active;
    Index scheduled=0;
    std::uint64_t clock=0,started=0;
    void build(const Program&,Graph&,States&,Captions&,EventOut<Index>);
    int advance(Graph&,std::uint64_t,int);
};
}
