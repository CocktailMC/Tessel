#pragma once
#include <tessel/fast.hpp>

namespace tessel::fast::internal {
using Index=std::int64_t;
enum class Kind {
    Text, Rule, Panel, Image, Button, Tab, IconButton, Primary, Choice, Card,
    Status, Badge, Avatar, Progress, Switch, Ruler, Marker, Link
};
struct Binding {
    std::string literal, table, state;
};
struct Condition {
    std::string state;
    Index value=0;
};
struct Widget {
    Kind kind;
    int line=0, column=0;
    std::string key;
    ct_rect bounds;
    Binding text, detail, note, image;
    Condition visible, selected;
    std::string icon;
    std::uint32_t ink=0x151515, paper=0xf7f7f4, accent=0xffe41c;
    Face face=Face::Normal;
    int size=24, radius=0, value=0;
    bool center=false;
    Transition enter{}, hover{};
    bool button() const;
};
struct Wire {
    std::string source, target, action;
    Index value=0;
    int line=0, column=0;
};
struct Program {
    std::string name;
    int width=0,height=0;
    std::uint32_t background=0xf7f7f4;
    std::vector<Widget> widgets;
    std::map<std::string,Index> initial;
    std::map<std::string,std::string> strings;
    std::map<std::string,std::vector<std::string>> tables;
    std::map<std::string,Sprite> sprites;
    std::vector<std::string> events;
    std::vector<Wire> wires;
};
Program parse(std::string_view source);

struct Item {
    ct_rect bounds;
    std::string text, detail, note;
    Sprite image;
    bool selected, focused, pressed;
    float hover, select;
    Pose pose;
};
void render(Picture&, const Widget&, const Item&, float scale);
}
