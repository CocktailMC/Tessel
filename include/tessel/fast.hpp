#pragma once
#include "column.hpp"
#include <map>

namespace tessel::fast {

// All times are in milliseconds. Animations affect presentation only.
enum class Motion {
    None, Fade, Rise, Drop, SlideLeft, SlideRight, Zoom, Pop, Bounce, Shake,
    Lift, Press, Pulse, Float, Wipe, Underline, Grow
};
struct Transition {
    Motion motion = Motion::None;
    int duration = 0, delay = 0;
};
struct Pose {
    float x=0, y=0, scale=1, opacity=1, reveal=1, underline=0;
};
Pose evaluate(Motion, float progress);

struct Sprite {
    std::string atlas;
    ct_rect source{};
};
enum class Face { Normal, Bold, Display, Serif, Mono };
struct Command {
    enum class Kind { Box, Text, Image } kind;
    ct_rect bounds;
    std::uint32_t color;
    float radius=0;
    std::string text{};
    int pixels=0;
    Face face=Face::Normal;
    bool center=false;
    Sprite sprite{};
    float opacity=1;
};
struct Picture {
    int width, height;
    bool animating=false;
    std::vector<Command> commands;
};
using Assets = std::map<std::string,std::string>;
// SVG images reference explicitly supplied URLs only. Omit assets to draw placeholders.
std::string svg(const Picture&, const Assets& urls = {});

class Scene {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    explicit Scene(std::string_view source);
    ~Scene();
    Scene(const Scene&)=delete;
    Scene& operator=(const Scene&)=delete;
    const std::string& name() const;
    Column& column();
    Graph& graph();
    ValueOut<std::int64_t> state(std::string_view key) const;
    // Backing sources for string fields declared by the document.
    ValueOut<std::string> text(std::string_view key) const;
    EventOut<Unit> event(std::string_view key) const;
    // Sample after column().update(). The returned picture owns all its data.
    Picture sample(std::uint64_t elapsedMs, bool reducedMotion=false);
};
}
