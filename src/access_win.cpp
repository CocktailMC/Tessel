#include "access.hpp"
#include <SDL3/SDL.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include <uiautomation.h>
#include <algorithm>
#include <atomic>
#include <mutex>

namespace tessel::detail {
namespace {
using Id = std::uint64_t;
struct Item {
    Id id;
    std::string name, key;
    UiaRect rect;
    bool button, enabled, focused;
    bool field=false;
    std::optional<ListPosition> position{};
};
using Items = std::vector<Item>;
struct Shared {
    HWND hwnd;
    std::mutex mutex;
    std::shared_ptr<const Items> items;
    std::vector<std::pair<Id,bool>> requests;
    std::shared_ptr<const Items> snapshot() {
        std::lock_guard lock(mutex);
        return items;
    }
};
BSTR utf16(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,nullptr,0);
    if (!n) return nullptr;
    BSTR result = SysAllocStringLen(nullptr,n-1);
    if (result) MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,result,n);
    return result;
}

// Providers can outlive the window. Use immutable snapshots and post requests
// by generation, never call the graph from a COM thread.
class Provider final : public IRawElementProviderSimple, public IRawElementProviderFragment,
                       public IRawElementProviderFragmentRoot, public IInvokeProvider {
    std::atomic<ULONG> refs{1};
    std::shared_ptr<Shared> shared;
    Id id;
    bool button;
    HRESULT request(bool invoke) {
        std::lock_guard lock(shared->mutex);
        if (!shared->items) return UIA_E_ELEMENTNOTAVAILABLE;
        auto it = std::ranges::find(*shared->items,id,&Item::id);
        if (it == shared->items->end()) return UIA_E_ELEMENTNOTAVAILABLE;
        if ((!it->button && (invoke || !it->field)) || !it->enabled) return UIA_E_ELEMENTNOTENABLED;
        try { shared->requests.emplace_back(id,invoke); }
        catch (...) { return E_OUTOFMEMORY; }
        return S_OK;
    }
    HRESULT fragment(const Item& item, IRawElementProviderFragment** out) {
        *out = new(std::nothrow) Provider(shared,item.id,item.button);
        return *out ? S_OK : E_OUTOFMEMORY;
    }
public:
    Provider(std::shared_ptr<Shared> s, Id i=0, bool b=false) : shared(std::move(s)),id(i),button(b) {}
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        auto left = --refs;
        if (!left) delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid==IID_IUnknown || iid==__uuidof(IRawElementProviderSimple))
            *out = static_cast<IRawElementProviderSimple*>(this);
        else if (iid==__uuidof(IRawElementProviderFragment))
            *out = static_cast<IRawElementProviderFragment*>(this);
        else if (!id && iid==__uuidof(IRawElementProviderFragmentRoot))
            *out = static_cast<IRawElementProviderFragmentRoot*>(this);
        else if (button && iid==__uuidof(IInvokeProvider)) *out = static_cast<IInvokeProvider*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* out) override {
        *out = ProviderOptions_ServerSideProvider;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID pattern,IUnknown** out) override {
        *out = nullptr;
        if (button && pattern==UIA_InvokePatternId) { *out = static_cast<IInvokeProvider*>(this); AddRef(); }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID property,VARIANT* out) override {
        VariantInit(out);
        auto items = shared->snapshot();
        if (!items) return UIA_E_ELEMENTNOTAVAILABLE;
        auto it = std::ranges::find(*items,id,&Item::id);
        if (it==items->end()) return UIA_E_ELEMENTNOTAVAILABLE;
        auto flag = [&](bool b){ out->vt=VT_BOOL; out->boolVal=b ? VARIANT_TRUE : VARIANT_FALSE; };
        switch (property) {
        case UIA_ControlTypePropertyId:
            out->vt=VT_I4;
            out->lVal=!id ? UIA_PaneControlTypeId : button ? UIA_ButtonControlTypeId :
                      it->field ? UIA_EditControlTypeId : UIA_TextControlTypeId;
            break;
        case UIA_NamePropertyId: case UIA_AutomationIdPropertyId:
            out->vt=VT_BSTR;
            out->bstrVal=utf16(property==UIA_NamePropertyId ? it->name : it->key);
            if (!out->bstrVal) return E_OUTOFMEMORY;
            break;
        case UIA_IsControlElementPropertyId: case UIA_IsContentElementPropertyId: flag(true); break;
        case UIA_IsKeyboardFocusablePropertyId: flag((button || it->field) && it->enabled); break;
        case UIA_PositionInSetPropertyId: case UIA_SizeOfSetPropertyId:
            if (it->position) {
                auto n=property==UIA_PositionInSetPropertyId ? it->position->index+1 : it->position->count;
                if (n<=LONG_MAX) { out->vt=VT_I4; out->lVal=LONG(n); }
            }
            break;
        case UIA_HasKeyboardFocusPropertyId: flag(it->focused); break;
        case UIA_IsEnabledPropertyId: flag(it->enabled); break;
        case UIA_IsOffscreenPropertyId: flag(it->rect.width<=0 || it->rect.height<=0); break;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** out) override {
        *out = nullptr;
        if (!shared->snapshot()) return UIA_E_ELEMENTNOTAVAILABLE;
        return id ? S_OK : UiaHostProviderFromHwnd(shared->hwnd,out);
    }
    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection dir,IRawElementProviderFragment** out) override {
        *out = nullptr;
        auto items = shared->snapshot();
        if (!items) return UIA_E_ELEMENTNOTAVAILABLE;
        auto it = std::ranges::find(*items,id,&Item::id);
        if (it==items->end()) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!id && items->size()>1) {
            if (dir==NavigateDirection_FirstChild) return fragment((*items)[1],out);
            if (dir==NavigateDirection_LastChild) return fragment(items->back(),out);
        }
        if (id) {
            if (dir==NavigateDirection_Parent) return fragment(items->front(),out);
            if (dir==NavigateDirection_NextSibling && it+1!=items->end()) return fragment(it[1],out);
            if (dir==NavigateDirection_PreviousSibling && it-items->begin()>1) return fragment(it[-1],out);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** out) override {
        *out = nullptr;
        if (!id) return S_OK;
        *out = SafeArrayCreateVector(VT_I4,0,3);
        if (!*out) return E_OUTOFMEMORY;
        LONG parts[] = {UiaAppendRuntimeId,LONG(id>>32),LONG(id)};
        for (LONG i=0;i<3;++i) SafeArrayPutElement(*out,&i,&parts[i]);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* out) override {
        auto items = shared->snapshot();
        if (!items) return UIA_E_ELEMENTNOTAVAILABLE;
        auto it = std::ranges::find(*items,id,&Item::id);
        if (it==items->end()) return UIA_E_ELEMENTNOTAVAILABLE;
        *out=it->rect;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** out) override { *out=nullptr; return S_OK; }
    HRESULT STDMETHODCALLTYPE SetFocus() override { return request(false); }
    HRESULT STDMETHODCALLTYPE Invoke() override { return request(true); }
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** out) override {
        *out = new(std::nothrow) Provider(shared);
        return *out ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x,double y,IRawElementProviderFragment** out) override {
        *out=nullptr;
        auto items=shared->snapshot();
        if (!items) return UIA_E_ELEMENTNOTAVAILABLE;
        for (auto it=items->rbegin();it!=items->rend();++it) {
            auto r=it->rect;
            if (x>=r.left && x<r.left+r.width && y>=r.top && y<r.top+r.height) return fragment(*it,out);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment** out) override {
        *out=nullptr;
        auto items=shared->snapshot();
        if (!items) return UIA_E_ELEMENTNOTAVAILABLE;
        for (auto& item:*items) if (item.focused) return fragment(item,out);
        return S_OK;
    }
};

class Automation final : public Accessibility {
    Column& ui;
    std::string title;
    std::shared_ptr<Shared> shared = std::make_shared<Shared>();
    Provider* root = new Provider(shared);
    static LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR ref) {
        if (msg==WM_GETOBJECT && LONG(l)==UiaRootObjectId)
            return UiaReturnRawElementProvider(hwnd,w,l,reinterpret_cast<Provider*>(ref));
        return DefSubclassProc(hwnd,msg,w,l);
    }
public:
    Automation(Column& c,HWND hwnd,const char* text) : ui(c),title(text) {
        shared->hwnd=hwnd;
        SetWindowSubclass(hwnd,proc,1,reinterpret_cast<DWORD_PTR>(root));
    }
    ~Automation() override {
        RemoveWindowSubclass(shared->hwnd,proc,1);
        { std::lock_guard lock(shared->mutex); shared->items.reset(); }
        UiaReturnRawElementProvider(shared->hwnd,0,0,nullptr);
        root->Release();
    }
    void process() override {
        std::vector<std::pair<Id,bool>> pending;
        { std::lock_guard lock(shared->mutex); pending.swap(shared->requests); }
        for (auto [id,invoke] : pending) {
            if (invoke) ui.invoke(id);
            else ui.focus(id);
        }
    }
    void publish(const Snapshot& view) override {
        POINT p{};
        RECT r{};
        ClientToScreen(shared->hwnd,&p);
        GetClientRect(shared->hwnd,&r);
        double sx=double(r.right)/std::max(1,view.width),sy=double(r.bottom)/std::max(1,view.height);
        auto items=std::make_shared<Items>();
        items->push_back({0,title,"window",{double(p.x),double(p.y),double(r.right),double(r.bottom)},false,true,false});
        for (auto& row:view.rows) {
            auto b=row.bounds;
            auto label=row.role==Role::Number || (row.editor && !row.text.empty()) ? row.name+" "+row.text : row.name;
            items->push_back({row.id,std::move(label),row.key,
                {p.x+b.x*sx,p.y+b.y*sy,b.w*sx,b.h*sy},row.role==Role::Button,
                row.enabled && b.w>0 && b.h>0,row.focused,row.editor.has_value(),row.position});
        }
        auto old=shared->snapshot();
        { std::lock_guard lock(shared->mutex); shared->items=items; }
        if (!old || !UiaClientsAreListening()) return;
        bool structure=old->size()!=items->size();
        for (auto& item:*items) {
            auto prev=std::ranges::find(*old,item.id,&Item::id);
            bool added=prev==old->end();
            if (added) structure=true;
            bool focus=item.focused && (added || !prev->focused);
            if (!focus && (added || item.name==prev->name)) continue;
            auto* target=new Provider(shared,item.id,item.button);
            if (focus) UiaRaiseAutomationEvent(target,UIA_AutomationFocusChangedEventId);
            if (!added && item.name!=prev->name) {
                VARIANT before{},after{};
                before.vt=after.vt=VT_BSTR;
                before.bstrVal=utf16(prev->name);
                after.bstrVal=utf16(item.name);
                UiaRaiseAutomationPropertyChangedEvent(target,UIA_NamePropertyId,before,after);
                VariantClear(&before);
                VariantClear(&after);
            }
            target->Release();
        }
        if (structure) UiaRaiseStructureChangedEvent(root,StructureChangeType_ChildrenInvalidated,nullptr,0);
    }
};
}
std::unique_ptr<Accessibility> accessibility(Column& ui,SDL_Window* win,const char* title) {
    HWND hwnd=static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(win),SDL_PROP_WINDOW_WIN32_HWND_POINTER,nullptr));
    if (!hwnd) return {};
    return std::make_unique<Automation>(ui,hwnd,title);
}
}
