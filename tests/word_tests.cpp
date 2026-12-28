// Opt-in Microsoft Word integration test. No document path, title or text
// from an existing instance is read. Never switch to the test desktop or
// inject global input. Only the new blank document is eligible for editing.
#include "windows/desktop.hpp"
#include "windows_child.hpp"
#include "check.hpp"
#include <ole2.h>
#include <oleacc.h>
#include <string>
#include <utility>
#include <vector>

namespace {
struct Value {
    VARIANT v{};
    Value()=default;
    Value(int i) {v.vt=VT_I4;v.lVal=i;}
    Value(Value&& other) noexcept:v(std::exchange(other.v,VARIANT{})) {}
    Value& operator=(Value&& other) noexcept {
        VariantClear(&v);
        v=std::exchange(other.v,VARIANT{});
        return *this;
    }
    Value(const Value& other) { CHECK(SUCCEEDED(VariantCopy(&v,const_cast<VARIANT*>(&other.v)))); }
    ~Value(){VariantClear(&v);}
    IDispatch* object() const { CHECK(v.vt==VT_DISPATCH && v.pdispVal);return v.pdispVal; }
    long number() const { CHECK(v.vt==VT_I4);return v.lVal; }
    std::wstring text() const { CHECK(v.vt==VT_BSTR && v.bstrVal);return v.bstrVal; }

    Value call(const wchar_t* name, std::initializer_list<Value> args={},WORD mode=DISPATCH_PROPERTYGET) const {
        auto o=object();
        LPOLESTR key=const_cast<LPOLESTR>(name);
        DISPID id{};
        CHECK(SUCCEEDED(o->GetIDsOfNames(IID_NULL,&key,1,LOCALE_USER_DEFAULT,&id)));
        std::vector<VARIANT> reversed;
        for(auto it=args.end();it!=args.begin();) reversed.push_back((--it)->v);
        DISPPARAMS p{reversed.data(),nullptr,UINT(args.size()),0};
        Value answer;
        HRESULT status=o->Invoke(id,IID_NULL,LOCALE_USER_DEFAULT,mode,&p,&answer.v,nullptr,nullptr);
        if(FAILED(status)) {
            std::wcerr<<L"Word member "<<name<<L" failed, HRESULT "<<std::hex<<unsigned(status)<<L"\n";
            throw std::runtime_error("Word object model unavailable");
        }
        return answer;
    }
};
struct Word {
    DesktopChild child;
    PROCESS_INFORMATION& info=child.info;
    HWND root{},pane{};
    Value window,app;
    bool safeToClose=false;
    void start(std::wstring& desktop) {
        wchar_t path[32768]{};
        DWORD bytes=sizeof(path);
        CHECK(RegGetValueW(HKEY_LOCAL_MACHINE,
            L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\WINWORD.EXE",
            nullptr,RRF_RT_REG_SZ,nullptr,path,&bytes)==ERROR_SUCCESS);
        std::wstring args=L"\""+std::wstring(path)+L"\" /a /w";
        child.start(path,args,desktop);
        // Wait for the document model, not just a visible startup window.
        const auto start=GetTickCount64();
        while(GetTickCount64()-start<45000) {
            Sleep(100);
            if(WaitForSingleObject(info.hProcess,0)==WAIT_OBJECT_0) break;
            for(HWND w=nullptr;(w=FindWindowExW(nullptr,w,L"OpusApp",nullptr));) {
                DWORD owner{};
                GetWindowThreadProcessId(w,&owner);
                if(owner!=info.dwProcessId || !IsWindowVisible(w)) continue;
                root=w;
                GUITHREADINFO gui{};
                gui.cbSize=sizeof(gui);
                if(!GetGUIThreadInfo(GetWindowThreadProcessId(w,nullptr),&gui)) continue;
                HWND focus=gui.hwndFocus;
                if(!focus || GetAncestor(focus,GA_ROOT)!=w) continue;
                wchar_t cls[64]{};
                GetClassNameW(focus,cls,64);
                if(std::wstring_view(cls)!=L"_WwG") continue;
                pane=focus;
                IDispatch* obj{};
                if(FAILED(AccessibleObjectFromWindow(pane,OBJID_NATIVEOM,IID_IDispatch,
                          reinterpret_cast<void**>(&obj))) || !obj) continue;
                window=Value{};
                window.v.vt=VT_DISPATCH;
                window.v.pdispVal=obj;
                app=window.call(L"Application");
                auto count=app.call(L"Documents").call(L"Count").number();
                if(!count) continue;
                if(count!=1) std::cerr<<"Expected 1 blank document, got "<<count<<"\n";
                CHECK(count==1);
                auto doc=window.call(L"Document");
                CHECK(doc.call(L"Path").text().empty());
                CHECK(doc.call(L"Content").call(L"Text").text()==L"\r");
                safeToClose=true;
                std::cout<<"Blank Word document ready in "<<GetTickCount64()-start<<" ms\n";
                return;
            }
        }
        std::cerr<<"No blank editable Word document on isolated desktop. Root: "
                 <<bool(root)<<", document pane: "<<bool(pane)<<"\n";
        CHECK(false);
    }
    void checkFocus(int line) {
        GUITHREADINFO gui{};
        gui.cbSize=sizeof(gui);
        CHECK(GetGUIThreadInfo(GetWindowThreadProcessId(root,nullptr),&gui));
        if(gui.hwndFocus!=pane) {
            std::cerr<<"Unexpected focus at "<<line<<", Word window active: "
                     <<(gui.hwndActive==root)<<"\n";
        }
        CHECK(gui.hwndFocus==pane);
    }
    ~Word() {
        if(!info.hProcess) return;
        if(safeToClose) {
            try {
                if(app.call(L"Documents").call(L"Count").number()==1)
                    app.call(L"Quit",{0},DISPATCH_METHOD);
            } catch(...) {}
        } else {
            for(HWND w=nullptr;(w=FindWindowExW(nullptr,w,L"OpusApp",nullptr));) {
                DWORD owner{};
                GetWindowThreadProcessId(w,&owner);
                if(owner==info.dwProcessId) PostMessageW(w,WM_CLOSE,0,0);
            }
        }
        app={};window={};
        if(WaitForSingleObject(info.hProcess,12000)==WAIT_TIMEOUT)
            std::cerr<<"Closing isolated Word process via the test job\n";
    }
};

void exercise(std::wstring& desktop) {
    auto source=CreateWindowExW(0,L"STATIC",L"",WS_POPUP|WS_VISIBLE,
                                 GetSystemMetrics(SM_XVIRTUALSCREEN),GetSystemMetrics(SM_YVIRTUALSCREEN),
                                 GetSystemMetrics(SM_CXVIRTUALSCREEN),GetSystemMetrics(SM_CYVIRTUALSCREEN),
                                 nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    CHECK(source);
    Word word;
    word.start(desktop);
    Sleep(1200);
    word.checkFocus(__LINE__);
    auto doc=word.window.call(L"Document");
    auto table=doc.call(L"Tables").call(L"Add",{doc.call(L"Content"),1,1},DISPATCH_METHOD);
    auto cell=table.call(L"Cell",{1,1},DISPATCH_METHOD);
    cell.call(L"Range").call(L"Select",{},DISPATCH_METHOD);
    word.window.call(L"Selection").call(L"Collapse",{1},DISPATCH_METHOD);
    Sleep(250);
    word.checkFocus(__LINE__);
    const std::wstring prefix=L"地址 ",address=L"映月路 26 号 3 楼";
    for(auto c:prefix) CHECK(PostMessageW(word.pane,WM_CHAR,c,1));
    for(int i=0;i<50 && !cell.call(L"Range").call(L"Text").text().starts_with(prefix);++i) Sleep(40);
    CHECK(cell.call(L"Range").call(L"Text").text().starts_with(prefix));
    auto insertion=[&]{return word.window.call(L"Selection").call(L"Start").number();};
    const auto before=insertion();
    auto rect=peek::win::bounds(word.root);
    auto beneath=GetWindow(word.root,GW_HWNDNEXT);
    // Put a real label below the pointer and verify it is inside the unshaded
    // part of the reveal, even if Word opened on a secondary display.
    POINT at{rect.x+rect.w/2,rect.y+rect.h/4};
    const peek::Point p{double(at.x),double(at.y)};
    CHECK(ScreenToClient(source,&at));
    auto label=CreateWindowExW(0,L"STATIC",address.c_str(),WS_CHILD|WS_VISIBLE|SS_CENTER|SS_CENTERIMAGE,
                                at.x-110,at.y-15,220,30,source,nullptr,GetModuleHandleW(nullptr),nullptr);
    CHECK(label);
    UpdateWindow(source);
    UpdateWindow(label);
    RECT labelRect{};
    CHECK(GetWindowRect(label,&labelRect));
    const auto reveal=peek::quick(rect,p,GetDpiForWindow(word.root)/96.);
    for(auto x:{labelRect.left,labelRect.right-1}) for(auto y:{labelRect.top,labelRect.bottom-1}) {
        peek::Point corner{double(x),double(y)};
        CHECK(peek::win::bounds(source).contains(corner));
        CHECK(reveal.revealed(corner) && (reveal.ink(corner)>>24)<32);
    }
    peek::win::Activity activity;
    CHECK(activity.start(word.root,p,peek::Settings{},0));
    CHECK(activity.advance(130,true) && activity.source()==source);
    CHECK(activity.mouse(peek::Action::middleDown,p,140));
    CHECK(activity.advance(155,false) && activity.pinned());
    word.checkFocus(__LINE__);
    CHECK(insertion()==before);
    CHECK(word.window.call(L"Selection").call(L"Tables").call(L"Count").number()==1);
    size_t typed=0;
    for(wchar_t ch:address) {
        word.checkFocus(__LINE__);
        CHECK(PostMessageW(word.pane,WM_CHAR,ch,1));
        Sleep(80);
        word.checkFocus(__LINE__);
        ++typed;
        std::wstring result;
        for(int i=0;i<24;++i) {
            Sleep(30);
            result=cell.call(L"Range").call(L"Text").text();
            if(result.starts_with(prefix+address.substr(0,typed))) break;
        }
        if(!result.starts_with(prefix+address.substr(0,typed))) {
            std::cerr<<"Word character "<<typed<<" not delivered, cell length "<<result.size()<<"\n";
            CHECK(false);
        }
    }
    Sleep(100);
    CHECK(activity.advance(700,false));
    word.checkFocus(__LINE__);
    CHECK(cell.call(L"Range").call(L"Text").text().starts_with(prefix+address));
    const auto after=insertion();
    CHECK(after==before+long(address.size()));
    activity.dismiss(710);
    CHECK(!activity.advance(940,false));
    CHECK(peek::win::bounds(word.root)==rect);
    CHECK(GetWindow(word.root,GW_HWNDNEXT)==beneath);
    word.checkFocus(__LINE__);
    CHECK(insertion()==after);
    DestroyWindow(source);
}
} // namespace

int main() {
    try {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        auto desktop=L"PaperPeekWordTest"+std::to_wstring(GetCurrentProcessId());
        auto desk=CreateDesktopW(desktop.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
        CHECK(desk && SetThreadDesktop(desk));
        CHECK(SUCCEEDED(OleInitialize(nullptr)));
        exercise(desktop);
        OleUninitialize();
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<"\n";
        return 1;
    }
}
