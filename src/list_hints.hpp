#pragma once
#include <tessel/column.hpp>
#include <algorithm>
#include <array>

namespace tessel::detail {
// A bounded accelerator shared by one list's input router and its graph
// consumer on the UI thread. Never retain a snapshot or trust an offset:
// the model may have changed, or a batch may have been discarded or retried.
struct ListHints {
    static std::shared_ptr<const ListHints> bind(Column&,const std::string& key);

    static std::uint32_t sourceIndex(const ListModel& model,std::size_t index) {
        return model.order ? model.order->at(index) : std::uint32_t(index);
    }
    void remember(std::uint32_t key,const ListModel& model,std::size_t index) {
        // Newest first, including repeated activations in the same batch.
        std::move_backward(entries.begin(),entries.end()-1,entries.end());
        entries.front()={key,sourceIndex(model,index)};
        used=std::min(used+1,entries.size());
    }
    std::optional<std::size_t> find(std::uint32_t key) const {
        for (std::size_t i=0;i<used;++i)
            if (entries[i].key==key) return entries[i].offset;
        return {};
    }
private:
    struct Entry { std::uint32_t key,offset; };
    std::array<Entry,8> entries{};
    std::size_t used=0;
};
}
