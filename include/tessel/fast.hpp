#pragma once
#include "column.hpp"
#include <map>

namespace tessel::fast {

// All times are in milliseconds. Animations affect presentation only.
enum class Motion {
    None, Fade, Rise, Drop, SlideLeft, SlideRight, Zoom, Pop, Bounce, Shake,
    Lift, Press, Pulse, Float, Wipe, Underline, Grow,
    Spring, ZoomOut, Glide, Crossfade, Smooth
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
    // Optional native color key, applied to edge-connected pixels only.
    std::optional<std::uint32_t> key{};
    int tolerance=0;
};
enum class Face { Normal, Bold, Display, Serif, Mono, Field };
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

// Runs on a worker. Return a complete immutable snapshot with stable keys.
// Observe stop requests promptly. Never access the scene from the worker.
using Loader = std::function<ListModel(std::stop_token)>;

struct Notification {
    std::string text;
    bool unread;
    bool operator==(const Notification&) const = default;
};
class Scene {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    explicit Scene(std::string_view source);
    ~Scene();
    Scene(const Scene&)=delete;
    Scene& operator=(const Scene&)=delete;
    const std::string& name() const;
    // Commit changes with Column::update. Theme events are ordered with clicks.
    void setTheme(std::string_view name);
    std::string theme() const;
    std::string layout() const;
    void setProgress(std::string_view key, int percent);
    // Writes become visible at the next Column::update. Replacement and
    // cancellation invalidate even a completed job waiting for collection.
    void setItems(std::string_view source, ListModel items);
    void loadAsync(std::string_view source, Loader loader);
    void reload(std::string_view source);
    void cancelLoad(std::string_view source);
    ValueOut<ListModel> items(std::string_view source) const;
    EventOut<std::int64_t> activated(std::string_view list) const;
    // For a button with RequiresSelection. Each accepted click carries the
    // displayed key, even if a later action in the batch changes selection.
    EventOut<std::int64_t> selectionClick(std::string_view button) const;
    void navigate(std::string_view page);
    void back();
    void forward();
    std::string page() const;
    std::string activeLayer() const;
    void notify(std::string message);
    std::vector<Notification> notifications() const;
    // Call after update. Returns milliseconds until the next toast timeout,
    // -1 for idle or 0 if a dismissal was queued for the next update.
    int advanceTime(std::uint64_t elapsedMs);
    Column& column();
    Graph& graph();
    ValueOut<std::int64_t> state(std::string_view key) const;
    // String fields are writable sources. Search queries and formatted
    // percentages are read-only outputs of the editor and formatter.
    ValueOut<std::string> text(std::string_view key) const;
    EventOut<Unit> event(std::string_view key) const;
    // Sample after column().update(). The returned picture owns all its data.
    Picture sample(std::uint64_t elapsedMs, bool reducedMotion=false);
    // Native editing uses the same scalar advances as pointer and IME routing.
    Picture sampleMeasured(std::uint64_t elapsedMs, bool reducedMotion,
                   const std::function<int(int,char32_t,char32_t)>& measure);
    // Animation scheduling after either sample call, relative to elapsedMs.
    // -1 = idle, 0 = next display frame, positive = wait this many ms.
    // Input, graph work and notification timers can wake the host sooner.
    int nextFrameDelay() const;
};
}
