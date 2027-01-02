#pragma once
#include <tessel/fast_native.hpp>
#include <tessel/native.hpp>
namespace tessel::detail {
struct Animator;
using FrameProbe = bool (*)(Frame, const Snapshot&, void*);
void runProbed(const char*,int,int,const char*,Column&,FrameProbe,void*,Animator* = nullptr);
}
namespace tessel::fast {
void runProbed(Scene&,int,int,const Options&,detail::FrameProbe,void*);
}
