#pragma once
#include <tessel/native.hpp>

namespace tessel::detail {
// Optional timing interface. Leave the original Animator vtable intact.
struct FrameTimer {
    virtual ~FrameTimer()=default;
    virtual int schedule(std::uint64_t elapsed)=0;
};
struct Animator {
    virtual ~Animator()=default;
    // Return true only if another presentation is needed without new input.
    virtual bool draw(Frame, const Snapshot&, std::uint64_t elapsed)=0;
};
void runAnimated(const char*,int,int,const char*,Column&,Animator&);
}
