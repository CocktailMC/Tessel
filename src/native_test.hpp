#pragma once
#include <tessel/native.hpp>
namespace tessel::detail {
using FrameProbe = bool (*)(Frame, const Snapshot&, void*);
void runProbed(const char*,int,int,const char*,Column&,FrameProbe,void*);
}
