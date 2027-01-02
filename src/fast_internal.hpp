#pragma once
#include <tessel/fast.hpp>
#include <array>

namespace tessel::detail { struct FieldLayout; }
namespace tessel::fast::internal {
using Index=std::int64_t;
using ResetKey=std::array<Index,8>;
using States=std::map<std::string,ValueOut<Index>>;
using Captions=std::map<std::string,ValueOut<std::string>>;
enum class Kind {
    Text, Rule, Panel, Image, Button, Tab, IconButton, Primary, Choice, Card,
    Status, Badge, Avatar, Progress, Switch, Ruler, Marker, Link, SearchBox, Disclosure, MenuItem, Chip, Toast, Spinner, Skeleton, ListView
};
enum class Tone { Background, Ink, Surface, Muted, Accent, OnAccent, Border, Focus, Success, Fixed };
struct Palette {
    std::string name;
    std::array<std::uint32_t,9> rgb{0xf7f7f4,0x151515,0xffffff,0x565b5d,0xffe41c,
                                   0x151515,0xb3b3af,0x3872b7,0x2d9966};
    std::uint32_t operator[](Tone role) const { return rgb.at(std::size_t(role)); }
};
enum class Anchor { Center, Left, Right, Stretch };
struct Placement {
    ct_rect bounds;
    int size=0;
    Anchor anchor=Anchor::Center;
    int columns=1, gap=0;
    std::optional<std::size_t> guard;
    std::vector<std::size_t> rows;
};
struct Layout {
    std::string name;
    int maxWidth, width, height;
    int orHeight=0;
    bool portrait=false,inherit=false;
    std::vector<Placement> groups;
};
struct Binding {
    std::string literal, table, state;
};
struct Condition {
    std::string state;
    Index value=0;
    bool negate=false;
    bool matches(Index v) const { return (v==value)!=negate; }
};
struct Widget {
    Kind kind;
    std::size_t layer=0;
    int line=0, column=0;
    std::string key;
    ct_rect bounds;
    Binding text, detail, note, image;
    std::vector<Condition> visible;
    Condition selected;
    std::string filter,emptyFor,progress,items,search,requiresSelection;
    int rowHeight=44;
    Tone foreground=Tone::Ink, background=Tone::Background, highlight=Tone::Accent;
    std::string icon;
    std::uint32_t ink=0x151515, paper=0xf7f7f4, accent=0xffe41c;
    Face face=Face::Normal;
    int size=24, radius=0, value=0;
    bool center=false;
    Transition enter{}, hover{}, change{};
    bool button() const;
};
struct Layer {
    std::string name;
    std::optional<std::size_t> anchor;
    std::size_t panel, end;
};
struct Wire {
    std::string source, output, target, action;
    // Post appends an optional table lookup or confirmed list label to the literal.
    Binding message;
    enum class Target { Ordinary, Navigation, Layer, Notices, Data } type=Target::Ordinary;
    Index value=0;
    int line=0, column=0;
};
constexpr std::size_t noticeBytes=1024;
// Keep space for one UTF-8 scalar at each end of the label and an ellipsis.
constexpr std::size_t noticePrefixBytes=noticeBytes-2*4-std::string_view("…").size();
std::string noticeText(const std::string& prefix,std::string_view caption);
struct Program {
    std::string name;
    int width=0,height=0;
    std::uint32_t background=0xf7f7f4;
    std::vector<Widget> widgets;
    std::vector<Palette> themes;
    std::vector<Layout> layouts;
    std::map<std::string,Index> progress;
    std::map<std::string,Index> initial;
    std::map<std::string,std::vector<std::string>> resets;
    std::map<std::string,std::string> strings;
    std::map<std::string,std::vector<std::string>> tables;
    std::map<std::string,Sprite> sprites;
    std::vector<std::string> events,sources;
    std::vector<Wire> wires;
    std::vector<Layer> layers;
    std::string navigator,inbox;
    std::vector<std::string> pages;
    int capacity=0,timeout=0;
    // Validating list activations takes place in the batched event lane.
    // Consume other actions there too so later clicks cannot overtake them.
    Policy actionPolicy() const { return sources.empty() ? Policy::Immediate : Policy::Batched; }
};
Program parse(std::string_view source);
const Layout* choose(const Program&,int width,int height);
float scale(const Program&,const Layout*,int width,int height);
void arrange(const Program&,int width,int height,std::span<ct_rect> bounds);
float layerScale(const Program&,const Layer&,int width,int height);

using Measure=std::function<int(int,char32_t,char32_t)>;
struct Item {
    ct_rect bounds;
    std::string text, detail, note;
    Sprite image;
    bool selected, focused, pressed;
    float hover, select;
    Pose pose;
    float progress=0, phase=0;
    const RowSnapshot* row=nullptr;
    const detail::FieldLayout* drag=nullptr;
    const Measure* measure=nullptr;
};
void renderList(Picture&,const Widget&,std::span<const RowSnapshot>,const Palette&,const Measure&);
void render(Picture&, const Widget&, const Item&, float scale, const Palette&);
}
