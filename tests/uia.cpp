#include "access_win_test.hpp"
#include <wrl/client.h>
#include <iostream>
#include <thread>

using namespace tessel;
using Microsoft::WRL::ComPtr;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while(false)

namespace {
struct Window {
    HWND handle=CreateWindowExW(0,L"STATIC",L"Tessel UIA",WS_POPUP,0,0,400,300,
                               nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    ~Window() { if (handle) DestroyWindow(handle); }
};

std::wstring read(IValueProvider* provider) {
    BSTR value=nullptr;
    CHECK(provider->get_Value(&value)==S_OK && value);
    std::wstring result(value,SysStringLen(value));
    SysFreeString(value);
    return result;
}

void test() {
    Graph g;
    Column ui(g);
    auto query=ui.textField("query","搜索","中文");
    ui.button("go","Go");
    auto modal=ui.mount("modal",[](Graph& graph,Column& column) {
        return graph.expose(column.textField("other","Other","B").value);
    });
    Window window;
    CHECK(window.handle);
    ComPtr<IRawElementProviderFragment> root, field, button;
    auto bridge=detail::testAutomation(ui,window.handle,&root);
    auto publish=[&] { bridge->publish(ui.update(400,300)); };
    publish();
    CHECK(root->Navigate(NavigateDirection_FirstChild,&field)==S_OK && field);
    CHECK(field->Navigate(NavigateDirection_NextSibling,&button)==S_OK && button);
    ComPtr<IRawElementProviderSimple> simple;
    CHECK(field.As(&simple)==S_OK);
    ComPtr<IUnknown> pattern;
    CHECK(simple->GetPatternProvider(UIA_ValuePatternId,&pattern)==S_OK && pattern);
    ComPtr<IValueProvider> value, other;
    CHECK(pattern.As(&value)==S_OK);
    CHECK(button.As(&other)==E_NOINTERFACE);
    BOOL readOnly=TRUE;
    CHECK(value->get_IsReadOnly(&readOnly)==S_OK && !readOnly);
    CHECK(read(value.Get())==L"中文");
    CHECK(value->SetValue(L"x\ny")==E_INVALIDARG);
    CHECK(value->SetValue(nullptr)==E_INVALIDARG);
    CHECK(!ui.pending());

    // Cross-thread calls must enqueue owned copies, even if the caller discards
    // the buffer before the UI thread processes the request.
    HRESULT result=E_FAIL;
    std::thread caller([&] {
        std::wstring input=L"浅蓝🍵";
        result=value->SetValue(input.c_str());
    });
    caller.join();
    CHECK(result==S_OK && !ui.pending());
    CHECK(read(value.Get())==L"中文");
    bridge->process();
    CHECK(ui.pending() && g.read(query.value)=="中文");
    publish();
    CHECK(read(value.Get())==L"浅蓝🍵" && g.read(query.value)=="浅蓝🍵");
    VARIANT label{};
    CHECK(simple->GetPropertyValue(UIA_NamePropertyId,&label)==S_OK && label.vt==VT_BSTR);
    CHECK(std::wstring(label.bstrVal)==L"搜索");
    VariantClear(&label);

    CHECK(ui.editText({EditKind::Compose,"lan"}));
    publish();
    CHECK(read(value.Get())==L"浅蓝🍵");
    CHECK(value->SetValue(L"override")==HRESULT(UIA_E_INVALIDOPERATION));
    ui.route({InputKind::Cancel});
    publish();
    CHECK(value->SetValue(L"stale")==S_OK);
    ui.pushFocus(modal.scope);
    bridge->process();
    publish();
    CHECK(g.read(query.value)=="浅蓝🍵" && g.read(modal.ports)=="B");
    CHECK(value->SetValue(L"blocked")==HRESULT(UIA_E_ELEMENTNOTENABLED));
    ui.popFocus();
    publish();
    CHECK(value->SetValue(L"")==S_OK);
    bridge->process();
    publish();
    CHECK(read(value.Get()).empty() && g.read(query.value).empty());
    bridge.reset();
    BSTR stale=nullptr;
    CHECK(value->get_Value(&stale)==HRESULT(UIA_E_ELEMENTNOTAVAILABLE) && !stale);
    CHECK(value->SetValue(L"stale")==HRESULT(UIA_E_ELEMENTNOTAVAILABLE));
}
}

int main() try {
    test();
    std::cout<<"UIA value pattern and lifetime passed\n";
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
