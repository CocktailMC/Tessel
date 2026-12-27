#pragma once
#include <tessel/column.hpp>

struct SDL_Window;
namespace tessel::detail {
class Accessibility {
public:
    virtual ~Accessibility() = default;
    virtual void publish(const Snapshot&) = 0;
    virtual void process() = 0;
};
std::unique_ptr<Accessibility> accessibility(Column&,SDL_Window*,const char* title);
}
