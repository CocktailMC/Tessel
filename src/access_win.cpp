#include "access.hpp"
#include "access_text.hpp"
#include "layers.hpp"
#include "editor.hpp"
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
#ifdef TESSEL_TESTING
#include "access_win_test.hpp"
#endif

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
    std::string value{};
    bool composing=false;
    Semantic semantic=Semantic::Default;
};
using Items = std::vector<Item>;
enum class Operation { Focus, Invoke, SetValue };
struct Request {
    Id id;
    Operation operation;
    std::string value;
};
struct Shared {
    HWND hwnd;
    std::mutex mutex;
    std::shared_ptr<const Items> items;
    std::vector<Request> requests;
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
                       public IRawElementProviderFragmentRoot, public IInvokeProvider, public IValueProvider {
    std::atomic<ULONG> refs{1};
    std::shared_ptr<Shared> shared;
    Id id;
    bool button, field;
    HRESULT request(Operation operation,std::string value={}) {
        std::lock_guard lock(shared->mutex);
        if (!shared->items) return UIA_E_ELEMENTNOTAVAILABLE;
        auto it = std::ranges::find(*shared->items,id,&Item::id);
        if (it == shared->items->end()) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!it->enabled || (!it->button && !it->field)) return UIA_E_ELEMENTNOTENABLED;
        if ((operation==Operation::Invoke && !it->button) ||
            (operation==Operation::SetValue && (!it->field || it->composing))) return UIA_E_INVALIDOPERATION;
        try { shared->requests.push_back({id,operation,std::move(value)}); }
        catch (...) { return E_OUTOFMEMORY; }
        return S_OK;
    }
    HRESULT fragment(const Item& item, IRawElementProviderFragment** out) {
        *out = new(std::nothrow) Provider(shared,item.id,item.button,item.field);
        return *out ? S_OK : E_OUTOFMEMORY;
    }
public:
    Provider(std::shared_ptr<Shared> s, Id i=0, bool b=false, bool f=false)
        : shared(std::move(s)),id(i),button(b),field(f) {}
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
        else if (field && iid==__uuidof(IValueProvider)) *out = static_cast<IValueProvider*>(this);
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
        if (field && pattern==UIA_ValuePatternId) { *out = static_cast<IValueProvider*>(this); AddRef(); }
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
            switch (it->semantic) {
            case Semantic::Menu: out->lVal=UIA_MenuControlTypeId; break;
            case Semantic::MenuItem: out->lVal=UIA_MenuItemControlTypeId; break;
            case Semantic::Dialog: out->lVal=UIA_PaneControlTypeId; break;
            case Semantic::Notification: out->lVal=UIA_StatusBarControlTypeId; break;
            case Semantic::Default:
                out->lVal=!id ? UIA_PaneControlTypeId : button ? UIA_ButtonControlTypeId :
                          it->field ? UIA_EditControlTypeId : UIA_TextControlTypeId;
                break;
            }
            break;
        case UIA_NamePropertyId: case UIA_AutomationIdPropertyId:
            out->vt=VT_BSTR;
            out->bstrVal=utf16(property==UIA_NamePropertyId ? it->name : it->key);
            if (!out->bstrVal) return E_OUTOFMEMORY;
            break;
        case UIA_IsControlElementPropertyId: case UIA_IsContentElementPropertyId: flag(true); break;
        case UIA_IsValuePatternAvailablePropertyId: flag(it->field); break;
        case UIA_ValueIsReadOnlyPropertyId: if (it->field) flag(false); break;
        case UIA_ValueValuePropertyId:
            if (it->field) {
                out->vt=VT_BSTR;
                out->bstrVal=utf16(it->value);
                if (!out->bstrVal) return E_OUTOFMEMORY;
            }
            break;
#ifdef UIA_IsDialogPropertyId
        case UIA_IsDialogPropertyId: flag(it->semantic==Semantic::Dialog); break;
#endif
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
    HRESULT STDMETHODCALLTYPE SetFocus() override { return request(Operation::Focus); }
    HRESULT STDMETHODCALLTYPE Invoke() override { return request(Operation::Invoke); }
    HRESULT STDMETHODCALLTYPE get_Value(BSTR* out) override {
        if (!out) return E_POINTER;
        *out=nullptr;
        VARIANT result{};
        auto hr=GetPropertyValue(UIA_ValueValuePropertyId,&result);
        if (FAILED(hr)) return hr;
        if (result.vt!=VT_BSTR) return UIA_E_INVALIDOPERATION;
        *out=result.bstrVal;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* out) override {
        if (!out) return E_POINTER;
        VARIANT result{};
        auto hr=GetPropertyValue(UIA_ValueIsReadOnlyPropertyId,&result);
        if (FAILED(hr)) return hr;
        if (result.vt!=VT_BOOL) return UIA_E_INVALIDOPERATION;
        *out=result.boolVal!=VARIANT_FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR text) override {
        if (!text) return E_INVALIDARG;
        try {
            int bytes=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text,-1,nullptr,0,nullptr,nullptr);
            if (!bytes) return E_INVALIDARG;
            std::string value(bytes,'\0');
            if (!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text,-1,value.data(),bytes,nullptr,nullptr))
                return E_INVALIDARG;
            value.pop_back();
            validateText(value);
            return request(Operation::SetValue,std::move(value));
        } catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
        catch (...) { return E_INVALIDARG; }
    }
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
#ifdef TESSEL_TESTING
    IRawElementProviderFragment* retainRoot() { root->AddRef(); return root; }
#endif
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
        std::vector<Request> pending;
        { std::lock_guard lock(shared->mutex); pending.swap(shared->requests); }
        for (auto& [id,op,value] : pending) {
            if (op==Operation::Invoke) ui.invoke(id);
            else if (op==Operation::SetValue) setAccessibleText(ui,id,std::move(value));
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
            auto label=row.role==Role::Number ? row.name+" "+row.text : row.name;
            items->push_back({row.id,std::move(label),row.key,
                {p.x+b.x*sx,p.y+b.y*sy,b.w*sx,b.h*sy},row.role==Role::Button,
                row.enabled && b.w>0 && b.h>0,row.focused,row.editor.has_value(),row.position,
                row.editor ? row.text : std::string{},row.editor && !row.editor->preedit.empty(),
                LayerRoutes::semantic(ui,row)});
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
            bool valueChanged=!added && item.field && item.value!=prev->value;
            bool nameChanged=!added && item.name!=prev->name;
            if (!focus && !nameChanged && !valueChanged) continue;
            auto* target=new Provider(shared,item.id,item.button,item.field);
            if (focus) UiaRaiseAutomationEvent(target,UIA_AutomationFocusChangedEventId);
            auto changed=[&](PROPERTYID property,const std::string& a,const std::string& b) {
                VARIANT before{},after{};
                before.vt=after.vt=VT_BSTR;
                before.bstrVal=utf16(a);
                after.bstrVal=utf16(b);
                UiaRaiseAutomationPropertyChangedEvent(target,property,before,after);
                VariantClear(&before);
                VariantClear(&after);
            };
            if (nameChanged) changed(UIA_NamePropertyId,prev->name,item.name);
            if (valueChanged) changed(UIA_ValueValuePropertyId,prev->value,item.value);
            target->Release();
        }
        if (structure) UiaRaiseStructureChangedEvent(root,StructureChangeType_ChildrenInvalidated,nullptr,0);
    }
};
}
#ifdef TESSEL_TESTING
std::unique_ptr<Accessibility> testAutomation(Column& ui,HWND hwnd,IRawElementProviderFragment** out) {
    auto bridge=std::make_unique<Automation>(ui,hwnd,"Tessel UIA");
    *out=bridge->retainRoot();
    return bridge;
}
#endif
std::unique_ptr<Accessibility> accessibility(Column& ui,SDL_Window* win,const char* title) {
    HWND hwnd=static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(win),SDL_PROP_WINDOW_WIN32_HWND_POINTER,nullptr));
    if (!hwnd) return {};
    return std::make_unique<Automation>(ui,hwnd,title);
}
}
