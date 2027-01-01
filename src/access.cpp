#include "access.hpp"
#ifdef TESSEL_ATSPI
#include "access_text.hpp"
#include "layers.hpp"
#include "editor.hpp"
#include "sd_bus.hpp"
#include <algorithm>
#include <string_view>

namespace tessel::detail {
namespace {
using Msg = sd_bus_message;
constexpr auto root = "/org/a11y/atspi/accessible/root";
constexpr auto window = "/org/a11y/atspi/accessible/window";
constexpr auto registry = "org.a11y.atspi.Registry";
constexpr auto accessible = "org.a11y.atspi.Accessible";
constexpr auto application = "org.a11y.atspi.Application";
constexpr auto action = "org.a11y.atspi.Action";
constexpr auto component = "org.a11y.atspi.Component";
constexpr auto textApi = "org.a11y.atspi.Text";
constexpr auto editableApi = "org.a11y.atspi.EditableText";
constexpr auto objectEvent = "org.a11y.atspi.Event.Object";
constexpr auto cache = "/org/a11y/atspi/cache";
constexpr auto itemType = "((so)(so)(so)iiassusau)";
struct Bus {
    sd_bus* ptr = nullptr;
    ~Bus() { sd_bus_flush_close_unref(ptr); }
};
struct Message {
    Msg* ptr = nullptr;
    ~Message() { sd_bus_message_unref(ptr); }
};
struct Object {
    std::string path, name, key;
    unsigned role, states;
    int index, children;
    std::uint64_t id;
    ct_rect rect;
    std::optional<ListPosition> position{};
    std::optional<AccessibleText> field{};
    unsigned highStates() const { return field ? 1u<<(38-32) : 0; } // selectable text
    bool button() const { return role==43 || role==35; }
    const char* parent() const { return role == 75 || role == 23 ? root : window; }
    const char* roleName() const {
        switch (role) {
        case 75: return "application";
        case 23: return "frame";
        case 43: return "push button";
        case 16: return "dialog";
        case 35: return "menu item";
        case 41: return "popup menu";
        case 101: return "notification";
        case 79: return "entry";
        default: return "label";
        }
    }
    void interfaces(Msg* m) const {
        sd_bus_message_open_container(m,'a',"s");
        sd_bus_message_append(m,"s",accessible);
        sd_bus_message_append(m,"s",role == 75 ? application : component);
        if (button()) sd_bus_message_append(m,"s",action);
        if (field) sd_bus_message_append(m,"ss",textApi,editableApi);
        sd_bus_message_close_container(m);
    }
};
class Atspi final : public Accessibility {
    Column& ui;
    std::string title, name, desktop = registry;
    std::vector<Object> objects;
    Bus bus;
    int appId = 0;
    bool registered = false;

    static int handle(Msg* m,void* data,sd_bus_error*) noexcept {
        unsigned char type = 0;
        if (sd_bus_message_get_type(m,&type)<0 || type!=1 || !sd_bus_message_get_interface(m)) return 0;
        try { return static_cast<Atspi*>(data)->request(m); }
        catch (...) {
            return sd_bus_reply_method_errorf(m,"org.freedesktop.DBus.Error.Failed","Tessel request failed");
        }
    }
    int textRequest(Msg* m,const Object& o,std::string_view iface,std::string_view method) {
        const auto& t=*o.field;
        auto reply=[&](bool ok) { return sd_bus_reply_method_return(m,"b",int(ok)); };
        int start,end,index;
        if (iface==editableApi) {
            const char* value;
            if (method=="SetTextContents" && sd_bus_message_read(m,"s",&value)>0)
                return reply(setAccessibleText(ui,o.id,value));
            if (method=="InsertText" && sd_bus_message_read(m,"isi",&start,&value,&end)>0) {
                if (end < -1) return reply(false);
                std::string_view bytes(value);
                if (end>=0) bytes=bytes.substr(0,byteAt(bytes,end));
                return reply(replaceAccessibleRange(ui,o.id,start,start,std::string(bytes)));
            }
            if (method=="DeleteText" && sd_bus_message_read(m,"ii",&start,&end)>0)
                return reply(replaceAccessibleRange(ui,o.id,start,end,{}));
            if (method=="CutText" || method=="PasteText") return reply(false);
            return 0;
        }
        if (method=="GetText" && sd_bus_message_read(m,"ii",&start,&end)>0)
            return sd_bus_reply_method_return(m,"s",t.slice(start,end).c_str());
        if (method=="GetCharacterAtOffset" && sd_bus_message_read(m,"i",&start)>0)
            return sd_bus_reply_method_return(m,"i",t.character(start));
        unsigned granularity;
        if (method=="GetStringAtOffset" && sd_bus_message_read(m,"iu",&index,&granularity)>0) {
            auto [lo,hi]=t.rangeAt(index,granularity);
            return sd_bus_reply_method_return(m,"sii",t.slice(lo,hi).c_str(),lo,hi);
        }
        if (method=="SetCaretOffset" && sd_bus_message_read(m,"i",&start)>0)
            return reply(selectAccessibleText(ui,o.id,start,start));
        bool selected=t.anchor!=t.caret;
        if (method=="GetNSelections") return sd_bus_reply_method_return(m,"i",int(selected));
        if (method=="GetSelection" && sd_bus_message_read(m,"i",&index)>0) {
            auto [lo,hi]=t.selection();
            if (!selected || index!=0) lo=hi=-1;
            return sd_bus_reply_method_return(m,"ii",lo,hi);
        }
        if (method=="AddSelection" && sd_bus_message_read(m,"ii",&start,&end)>0)
            return reply(!selected && start!=end && selectAccessibleText(ui,o.id,start,end));
        if (method=="SetSelection" && sd_bus_message_read(m,"iii",&index,&start,&end)>0)
            return reply(selected && index==0 && selectAccessibleText(ui,o.id,start,end));
        if (method=="RemoveSelection" && sd_bus_message_read(m,"i",&index)>0)
            return reply(selected && index==0 && selectAccessibleText(ui,o.id,t.caret,t.caret));
        return 0;
    }
    int request(Msg* m) {
        std::string_view path = sd_bus_message_get_path(m);
        std::string_view iface = sd_bus_message_get_interface(m);
        std::string_view method = sd_bus_message_get_member(m);
        auto array = [&](auto fill) {
            Message reply;
            if (sd_bus_message_new_method_return(m,&reply.ptr)<0) return -1;
            fill(reply.ptr);
            return sd_bus_send(bus.ptr,reply.ptr,nullptr);
        };
        auto self = name.c_str();
        if (path == cache && iface == "org.a11y.atspi.Cache" && method == "GetItems") {
            return array([&](Msg* out){
                sd_bus_message_open_container(out,'a',itemType);
                for (auto& o : objects) {
                    sd_bus_message_open_container(out,'r',"(so)(so)(so)iiassusau");
                    sd_bus_message_append(out,"(so)(so)(so)ii",self,o.path.c_str(),self,root,
                        o.role==75 ? desktop.c_str() : self,o.parent(),o.index,o.children);
                    o.interfaces(out);
                    sd_bus_message_append(out,"susau",o.name.c_str(),o.role,"",2,o.states,o.highStates());
                    sd_bus_message_close_container(out);
                }
                sd_bus_message_close_container(out);
            });
        }
        auto pos = std::ranges::find(objects,path,&Object::path);
        if (pos == objects.end()) return 0;
        auto& o = *pos;
        if (iface == "org.freedesktop.DBus.Properties") {
            const char *api,*field;
            if (sd_bus_message_read(m,"ss",&api,&field)<=0) return 0;
            std::string_view prop = field;
            if (method=="Set" && prop=="Id" && o.role==75) {
                if (sd_bus_message_read(m,"v","i",&appId)<=0) return 0;
                return sd_bus_reply_method_return(m,"");
            }
            if (method!="Get") return 0;
            if (o.field && std::string_view(api)==textApi) {
                if (prop=="CharacterCount") return sd_bus_reply_method_return(m,"v","i",o.field->count);
                if (prop=="CaretOffset") return sd_bus_reply_method_return(m,"v","i",o.field->caret);
            }
            auto text = [&](const char* v){ return sd_bus_reply_method_return(m,"v","s",v); };
            if (prop=="Name") return text(o.name.c_str());
            if (prop=="AccessibleId") return text(o.key.c_str());
            if (prop=="Description" || prop=="HelpText" || prop=="Locale") return text("");
            if (prop=="ChildCount") return sd_bus_reply_method_return(m,"v","i",o.children);
            if (prop=="Parent") return sd_bus_reply_method_return(m,"v","(so)",o.role==75 ? desktop.c_str() : self,o.parent());
            if (prop=="NActions") return sd_bus_reply_method_return(m,"v","i",int(o.button()));
            if (prop=="ToolkitName") return text("Tessel");
            if (prop=="ToolkitVersion" || prop=="Version") return text("0.1");
            if (prop=="AtspiVersion") return text("2.1");
            if (prop=="Id") return sd_bus_reply_method_return(m,"v","i",appId);
            if (prop=="version") return sd_bus_reply_method_return(m,"v","u",1u);
        }
        if (iface==accessible) {
            if (method=="GetRole") return sd_bus_reply_method_return(m,"u",o.role);
            if (method=="GetRoleName" || method=="GetLocalizedRoleName")
                return sd_bus_reply_method_return(m,"s",o.roleName());
            if (method=="GetState") return sd_bus_reply_method_return(m,"au",2,o.states,o.highStates());
            if (method=="GetApplication") return sd_bus_reply_method_return(m,"(so)",self,root);
            if (method=="GetIndexInParent") return sd_bus_reply_method_return(m,"i",o.index);
            if (method=="GetInterfaces") return array([&](Msg* out){o.interfaces(out);});
            if (method=="GetAttributes") {
                if (!o.position) return sd_bus_reply_method_return(m,"a{ss}",0);
                return sd_bus_reply_method_return(m,"a{ss}",2,
                    "posinset",std::to_string(o.position->index+1).c_str(),
                    "setsize",std::to_string(o.position->count).c_str());
            }
            if (method=="GetRelationSet") return sd_bus_reply_method_return(m,"a(ua(so))",0);
            if (method=="GetChildren") return array([&](Msg* out){
                sd_bus_message_open_container(out,'a',"(so)");
                for (int i=0;i<o.children;++i) sd_bus_message_append(out,"(so)",self,pos[i+1].path.c_str());
                sd_bus_message_close_container(out);
            });
            if (method=="GetChildAtIndex") {
                int i;
                if (sd_bus_message_read(m,"i",&i)<=0 || i<0 || i>=o.children)
                    return sd_bus_reply_method_return(m,"(so)","","/org/a11y/atspi/null");
                return sd_bus_reply_method_return(m,"(so)",self,pos[i+1].path.c_str());
            }
        }
        if (o.field && (iface==textApi || iface==editableApi)) return textRequest(m,o,iface,method);
        if (iface==action && o.button()) {
            if (method=="GetActions") return sd_bus_reply_method_return(m,"a(sss)",1,"click","","Space");
            int i;
            if (sd_bus_message_read(m,"i",&i)<=0) return 0;
            if (method=="DoAction") return sd_bus_reply_method_return(m,"b",int(i==0 && ui.invoke(o.id)));
            if (method=="GetName" || method=="GetLocalizedName") return sd_bus_reply_method_return(m,"s","click");
            if (method=="GetKeyBinding") return sd_bus_reply_method_return(m,"s","Space");
            if (method=="GetDescription") return sd_bus_reply_method_return(m,"s","");
        }
        if (iface==component) {
            if (method=="GrabFocus") return sd_bus_reply_method_return(m,"b",int(ui.focus(o.id)));
            if (method=="GetExtents") return sd_bus_reply_method_return(m,"(iiii)",
                int(o.rect.x),int(o.rect.y),int(o.rect.w),int(o.rect.h));
            if (method=="GetSize") return sd_bus_reply_method_return(m,"ii",int(o.rect.w),int(o.rect.h));
        }
        return 0;
    }
    void textChanges(const Object& o,const AccessibleText& before) {
        const auto& t=*o.field;
        auto path=o.path.c_str();
        if (t.value!=before.value) {
            auto change=t.changeFrom(before);
            if (change.oldEnd>change.start)
                sd_bus_emit_signal(bus.ptr,path,objectEvent,"TextChanged","siiva{sv}","delete",
                                   change.start,change.oldEnd-change.start,"s",change.fragment(before.value).c_str(),0);
            if (change.newEnd>change.start)
                sd_bus_emit_signal(bus.ptr,path,objectEvent,"TextChanged","siiva{sv}","insert",
                                   change.start,change.newEnd-change.start,"s",change.fragment(t.value).c_str(),0);
        }
        if (t.caret!=before.caret)
            sd_bus_emit_signal(bus.ptr,path,objectEvent,"TextCaretMoved","siiva{sv}","",t.caret,0,"i",0,0);
        if ((t.anchor!=t.caret || before.anchor!=before.caret) && t.selection()!=before.selection())
            sd_bus_emit_signal(bus.ptr,path,objectEvent,"TextSelectionChanged","siiva{sv}","",0,0,"i",0,0);
    }
public:
    Atspi(Column& c,const char* t) : ui(c),title(t) {}
    bool connect() {
        Bus session;
        Message answer;
        const char *address,*unique;
        if (sd_bus_open_user(&session.ptr)<0 ||
            sd_bus_call_method(session.ptr,"org.a11y.Bus","/org/a11y/bus","org.a11y.Bus","GetAddress",
                               nullptr,&answer.ptr,"")<0 ||
            sd_bus_message_read(answer.ptr,"s",&address)<=0 || sd_bus_new(&bus.ptr)<0 ||
            sd_bus_set_address(bus.ptr,address)<0 || sd_bus_set_bus_client(bus.ptr,1)<0 ||
            sd_bus_start(bus.ptr)<0 || sd_bus_get_unique_name(bus.ptr,&unique)<0 ||
            sd_bus_add_filter(bus.ptr,nullptr,handle,this)<0) return false;
        name = unique;
        return true;
    }
    void publish(const Snapshot& view) override {
        std::vector<Object> next;
        constexpr unsigned visible = (1u<<30)|(1u<<25), enabled = (1u<<8)|(1u<<24);
        next.push_back({root,title,"app",75,visible|enabled,-1,1,0,{}});
        next.push_back({window,title,"window",23,visible|enabled,0,int(view.rows.size()),0,
                        {0,0,float(view.width),float(view.height)}});
        for (auto& r : view.rows) {
            unsigned states = r.enabled ? enabled : 0;
            if (r.bounds.w>0 && r.bounds.h>0) states |= visible;
            if (r.canFocus()) states |= 1u<<11;
            if (r.editor) states |= (1u<<7)|(1u<<26); // editable, single-line
            if (r.focused) states |= 1u<<12;
            if (r.selected) {
                states |= 1u<<22; // ATSPI_STATE_SELECTABLE
                if (*r.selected) states |= 1u<<23; // ATSPI_STATE_SELECTED
            }
            if (r.pressed) states |= 1u<<20;
            auto role=r.role==Role::Button ? 43u : r.editor ? 79u : 29u;
            switch (LayerRoutes::semantic(ui,r)) {
            case Semantic::Menu: role=41; break;
            case Semantic::MenuItem: role=35; break;
            case Semantic::Dialog: role=16; if (r.enabled) states|=1u<<16; break;
            case Semantic::Notification: role=101; break;
            case Semantic::Default: break;
            }
            auto label = r.role==Role::Number ? r.name+" "+r.text : r.name;
            next.push_back({"/org/a11y/atspi/accessible/r"+std::to_string(r.id),
                std::move(label),r.key,role,
                states,int(next.size())-2,0,r.id,r.bounds,r.position});
            if (r.editor) next.back().field.emplace(r);
        }
        if (!registered) {
            objects.swap(next);
            Message reply;
            const char *parent,*path;
            if (sd_bus_call_method(bus.ptr,registry,root,"org.a11y.atspi.Socket","Embed",nullptr,
                &reply.ptr,"(so)",name.c_str(),root)>=0 && sd_bus_message_read(reply.ptr,"(so)",&parent,&path)>0) {
                desktop = parent;
                registered = true;
            }
            return;
        }
        auto focusChange=[&](const Object& o,bool focused) {
            sd_bus_emit_signal(bus.ptr,o.path.c_str(),objectEvent,"StateChanged","siiva{sv}",
                               "focused",int(focused),0,"i",0,0);
        };
        for (auto& old : objects) if (std::ranges::find(next,old.path,&Object::path)==next.end()) {
            if (old.states&(1u<<12)) focusChange(old,false);
            sd_bus_emit_signal(bus.ptr,window,objectEvent,"ChildrenChanged","siiva{sv}","remove",old.index,0,
                               "(so)",name.c_str(),old.path.c_str(),0);
        }
        for (auto& o : next) {
            auto prev = std::ranges::find(objects,o.path,&Object::path);
            if (prev==objects.end()) {
                sd_bus_emit_signal(bus.ptr,window,objectEvent,"ChildrenChanged","siiva{sv}","add",o.index,0,
                                   "(so)",name.c_str(),o.path.c_str(),0);
                if (o.states&(1u<<12)) focusChange(o,true);
                continue;
            }
            if (o.name != prev->name)
                sd_bus_emit_signal(bus.ptr,o.path.c_str(),objectEvent,"PropertyChange","siiva{sv}",
                                   "accessible-name",0,0,"s",o.name.c_str(),0);
            if (o.field && prev->field) textChanges(o,*prev->field);
            for (auto [bit,state] : {std::pair{12,"focused"},{8,"enabled"},{20,"pressed"},{23,"selected"},{25,"showing"}})
                if ((o.states^prev->states)&(1u<<bit))
                    sd_bus_emit_signal(bus.ptr,o.path.c_str(),objectEvent,"StateChanged","siiva{sv}",
                                       state,int(bool(o.states&(1u<<bit))),0,"i",0,0);
        }
        objects.swap(next);
    }
    void process() override {
        // Commit each accepted input before servicing dependent reads or edits.
        for (int i=0;i<64 && sd_bus_process(bus.ptr,nullptr)>0;++i)
            if (ui.pending()) break;
    }
};
}
std::unique_ptr<Accessibility> accessibility(Column& c,SDL_Window*,const char* title) {
    auto bridge = std::make_unique<Atspi>(c,title);
    if (!bridge->connect()) return {};
    return bridge;
}
}
#elif !defined(_WIN32)
namespace tessel::detail {
std::unique_ptr<Accessibility> accessibility(Column&,SDL_Window*,const char*) { return {}; }
}
#endif
