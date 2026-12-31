#pragma once
#include <tessel/paint.hpp>

namespace tessel {
// A projection of the search state. The caller owns the query, the filtering
// rule, the scroll reducer and the selected key. Only the list emits events.
struct SearchPanel {
    using Index=std::int64_t;
    struct Ports {
        KeyedListPorts list; // list.items receives the filtered model
        ValueIn<ListModel> source;
        ValueIn<Index> selected;
        ValueOut<std::string> summary,selection;
    };
    Ports operator()(Graph& g,Column& ui) const {
        static constexpr auto empty="列表为空";
        static constexpr auto noMatches="没有匹配项，请尝试其他关键词";
        auto source=g.map<ListModel,ListModel>("source",[](const ListModel& m){return m;});
        auto results=g.map<ListModel,ListModel>("results",[](const ListModel& m){return m;});
        auto summary=g.combine<ListModel,ListModel,std::string>("summary",
            [](const ListModel& all,const ListModel& hits)->std::string {
                if (!all.size()) return empty;
                if (!hits.size()) return noMatches;
                auto total="共 "+std::to_string(all.size())+" 行";
                if (hits.size()==all.size()) return total;
                return "匹配 "+std::to_string(hits.size())+" 行，"+total;
            });
        // Resolve against the original data even if the query hid this key.
        // Recompute the line number and label on model replacement.
        struct Choice {
            Index key;
            std::optional<std::size_t> index;
            std::string label;
            bool operator==(const Choice&) const = default;
        };
        auto lookup=g.combine<ListModel,Index,Choice>("lookup",[](const ListModel& all,Index key){
            Choice item{key,{},{}};
            if (key>=0 && key<=UINT32_MAX) item.index=all.indexOf(std::uint32_t(key));
            if (item.index) item.label=all.at(*item.index).label;
            return item;
        });
        auto caption=[](const Choice& item,const ListModel& hits)->LineCaption {
            if (item.key<0) return {"尚未选择","未选"};
            if (!item.index) return {"已选条目已移除","已移除",{"…"}};
            auto number=std::to_string(*item.index+1);
            auto title="已选第 "+number+" 行";
            if (!hits.indexOf(std::uint32_t(item.key),item.index))
                return {title+"（不在结果中）","不在结果中",{"已隐藏"}};
            return {title,"#"+number,{"已选"}};
        };
        auto selection=g.combine<Choice,ListModel,std::string>("selection",
            [caption](const Choice& item,const ListModel& hits)->std::string {
                auto line=caption(item,hits).title;
                if (item.index) {
                    line+="    ";
                    if (item.label.empty()) line+="（空行）";
                    else line+=item.label;
                }
                return line;
            });
        auto matches=ui.textLabel("matches",{26,16});
        auto chosen=ui.textLabel("chosen",{38,16});
        auto list=ui.keyedList("rows",{34,16},0,"（空行）");
        g.wire(source.out,summary.left);
        g.wire(results.out,summary.right);
        g.wire(source.out,lookup.left);
        g.wire(lookup.out,selection.left);
        g.wire(results.out,selection.right);
        g.wire(summary.out,matches);
        g.wire(selection.out,chosen);
        g.wire(results.out,list.items);

        ui.setLabelPaint("matches",summary.left,summary.right,[](const ListModel& all,const ListModel& hits){
            return [total=all.size(),count=hits.size()](Painter& p,const RowSnapshot& r){
                auto b=r.bounds;
                if (b.w>=420 && b.h>3 && total && count) {
                    b.w-=166;
                    p.text({b.x+b.w,b.y+3,166,b.h-3},"↑ ↓ 浏览   Enter 选中",14,0x446e68,true);
                }
                // Shorten the wording, never the digits. The slot retains
                // the full description for inspection, replay and speech.
                auto number=std::to_string(count);
                LineCaption status;
                if (!total) status={r.text,"空列表",{"空"}};
                else if (!count) status={r.text,"没有匹配项",{"无匹配","0 行","0"}};
                else if (count==total) status={r.text,number+" 行",{number}};
                else status={r.text,number+"/"+std::to_string(total),
                             {"匹配 "+number+" 行",number+" 行",number}};
                p.captionLine(b,r.text,status,r.pixels,r.color);
            };
        });
        ui.setLabelPaint("chosen",selection.left,selection.right,[caption](const Choice& item,const ListModel& hits){
            return [heading=caption(item,hits)](Painter& p,const RowSnapshot& r){
                auto b=r.bounds;
                p.rounded(b,0xdceee9,7);
                if (b.w>24 && b.h>7)
                    p.captionLine({b.x+12,b.y+7,b.w-24,b.h-7},r.text,heading,r.pixels,0x10544e);
            };
        });
        ui.setPaint("rows",[](Painter& p,const RowSnapshot& r){
            auto b=r.bounds;
            if (r.focused) p.rounded({b.x-2,b.y-2,b.w+4,b.h+4},0x13766b,8);
            p.rounded(b,r.pressed ? 0xbde2d8 : r.hovered ? 0xe3f2ef : 0xffffff,6);
            if (r.focused && b.w>=320 && b.h>=26 && r.text!="（空行）") {
                b.w-=96;
                p.text({b.x+b.w,b.y+7,88,b.h-7},"Ctrl+C 复制",13,0x446e68,true);
            }
            if (b.w>24 && b.h>5)
                p.singleLine({b.x+12,b.y+5,b.w-24,b.h-5},r.text,r.pixels,r.color);
        });
        return {{g.expose(results.in),g.expose(list.first),g.expose(list.scroll),g.expose(list.activate)},
                g.expose(source.in),g.expose(lookup.right),g.expose(summary.out),g.expose(selection.out)};
    }
};
}
