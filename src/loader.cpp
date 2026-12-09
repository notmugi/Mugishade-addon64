#define ImTextureID ImU64
#include <imgui.h>
#include "module_api.hpp"
#include <atomic>
#include <cstdio>
#include <string>
#include <new>
using namespace reshade;
using namespace reshade::api;
#include "shader_records.hpp"

static SRWLOCK gate=SRWLOCK_INIT;
static thread_local unsigned nesting;
static thread_local bool switching;
struct Read {
    Read(){if(!nesting++ && !switching)AcquireSRWLockShared(&gate);}
    ~Read(){if(!--nesting && !switching)ReleaseSRWLockShared(&gate);}
};
static HMODULE resident,host;
struct Image {
    HMODULE handle=nullptr;
    MugiModule api{};
    std::wstring path;
    void close(){api={}; if(handle){FreeLibrary(handle); handle=nullptr;} if(!path.empty()){DeleteFileW(path.c_str());path.clear();}}
};
static Image active;
static unsigned bank, generation;
static bool hotReload=false;
static std::atomic_uint devices,runtimes;
static std::atomic_bool requested;
static char status[256]="No implementation loaded.";
static bool fail(const char *why,DWORD code=0){
    snprintf(status,sizeof status,"Reload failed: %s (%lu). %s",why,code,active.handle?"Previous build still active.":"No active build.");
    log::message(log::level::warning,status); return false;
}
// Keep two reusable banks outside the install directory. A kernel-held lease
// prevents simultaneous clients from touching each other's banks, even after PID reuse.
static HANDLE lease=INVALID_HANDLE_VALUE;
static std::wstring prefix;
static bool cache(){
    if(lease!=INVALID_HANDLE_VALUE)return true;
    wchar_t root[32768];DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",root,DWORD(std::size(root)));
    if(!n || n>=std::size(root) || !(root[0] && (root[1]==L':' && (root[2]==L'\\' || root[2]==L'/') || root[0]==L'\\' && root[1]==L'\\')))return fail("invalid LOCALAPPDATA");
    std::wstring dir=std::wstring(root,n)+L"\\Mugishade-ShaderCache";
    if(!CreateDirectoryW(dir.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS)return fail("create reload cache",GetLastError());
    for(unsigned i=0;i<32;++i){auto base=dir+L"\\Mugishade-"+std::to_wstring(i);auto lock=base+L".lock";
        lease=CreateFileW(lock.c_str(),GENERIC_READ|GENERIC_WRITE|DELETE,0,nullptr,OPEN_ALWAYS,FILE_FLAG_DELETE_ON_CLOSE,nullptr);
        if(lease!=INVALID_HANDLE_VALUE){prefix.swap(base);return true;}
        auto err=GetLastError();if(err!=ERROR_SHARING_VIOLATION && err!=ERROR_ACCESS_DENIED)return fail("lock reload cache",err);
    }return fail("no writable reload cache slot");
}
static bool activate(effect_runtime *r) try {
    wchar_t name[32768];DWORD n=GetModuleFileNameW(resident,name,DWORD(std::size(name)));
    if(!n || n>=std::size(name))return fail("cannot locate loader",GetLastError());
    std::wstring dir(name,n);dir.resize(dir.find_last_of(L"\\/")+1);
    const auto source=dir+L"Mugishade.impl.dll";
    struct Candidate : Image { ~Candidate(){close();} } next;
    if(hotReload){
        if(!cache())return false;
        auto path=prefix+(bank?L"-A.dll":L"-B.dll");
        // Remove a stale inactive bank, never overwrite a link or a loaded DLL.
        if(!DeleteFileW(path.c_str()) && GetLastError()!=ERROR_FILE_NOT_FOUND)return fail("clear inactive reload bank",GetLastError());
        if(!CopyFileW(source.c_str(),path.c_str(),TRUE))return fail("copy Mugishade.impl.dll to cache",GetLastError());
        next.path.swap(path);
    }
    // Only owned cache paths go in Image::path: close() must never delete the installed DLL.
    next.handle=LoadLibraryExW(hotReload?next.path.c_str():source.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!next.handle)return fail("load implementation",GetLastError());
    auto open=reinterpret_cast<MugiOpen>(GetProcAddress(next.handle,"MugiOpenV1"));
    if(!open || !open(MUGI_CONTRACT,1-bank,resident,host,&next.api))return fail("incompatible implementation / shader records");
    auto &a=next.api;
    if(!a.build || !a.prepare || !a.device_init || !a.device_destroy || !a.runtime_init || !a.runtime_destroy
#define EVENT(e,fn) || !a.e
#include "module_events.inc"
#undef EVENT
    )return fail("incomplete callback table");
    if(r && !a.prepare(r))return fail("could not prepare new runtime state");
    // Past the commit point. The old DLL unpublishes bindings and frees its own
    // CRT allocations while both images and the device/runtime are still alive.
    if(r && active.handle){active.api.runtime_destroy(r); active.api.device_destroy(r->get_device());}
    active.close(); active.handle=next.handle; next.handle=nullptr;active.path.swap(next.path);active.api=a;bank=1-bank;
    snprintf(status,sizeof status,"Active: %.32s (generation %u)",a.build,++generation);log::message(log::level::info,status);return true;
} catch(const std::bad_alloc &){return fail("insufficient memory loading implementation");}
static void panel(effect_runtime *){
    Read read; if(ImGui::Button("Reload Mugishade addon64"))requested=true;
    ImGui::TextUnformatted(requested?"Queued for a quiet frame boundary.":status);
}
static void deviceInit(device *d){Read read;if(d->get_api()!=device_api::d3d11)return;d->create_private_data<MugiSlot>();++devices;if(active.handle)active.api.device_init(d);}
static void deviceDestroy(device *d){Read read;if(!d->get_private_data<MugiSlot>())return;if(active.handle)active.api.device_destroy(d);--devices;d->destroy_private_data<MugiSlot>();}
static void runtimeInit(effect_runtime *r){Read read;if(!r->get_device()->get_private_data<MugiSlot>())return;r->create_private_data<MugiSlot>();++runtimes;if(active.handle)active.api.runtime_init(r);}
static void runtimeDestroy(effect_runtime *r){Read read;if(!r->get_private_data<MugiSlot>())return;if(active.handle)active.api.runtime_destroy(r);--runtimes;r->destroy_private_data<MugiSlot>();}

// ReShade's pre-draw and effect events re-enter synchronously. Nested calls
// inherit the outer read lease, even when a writer is pending. Never wait for
// another thread to finish work on the render thread: defer a busy swap instead.
template<auto field,class Fn> struct Forward;
template<auto field,class R,class... Args> struct Forward<field,R(*)(Args...)>{
    static R run(Args... args){Read read;if(!switching && active.handle)return (active.api.*field)(args...);return R();}
};
static void frame(effect_runtime *r){
    Forward<&MugiModule::reshade_present,decltype(MugiModule::reshade_present)>::run(r);
    if(!requested || nesting || switching || !TryAcquireSRWLockExclusive(&gate))return;
    switching=true;
    if(requested.exchange(false)){
        if(devices==1 && runtimes==1 && r->get_private_data<MugiSlot>())activate(r);
        else fail("requires one active D3D11 device and runtime");
    }
    switching=false;ReleaseSRWLockExclusive(&gate);
}
extern "C" __declspec(dllexport) const char *NAME="Mugishade addon64";
extern "C" __declspec(dllexport) const char *DESCRIPTION="D3D11 capture and routing with reloadable Mugishade implementation";
extern "C" __declspec(dllexport) bool AddonInit(HMODULE mod,HMODULE rs){
    // Preflight GUI before SDK registration (a GUI mismatch must not leave a
    // registered entry pointing at an unloaded add-on).
    auto gui=reinterpret_cast<const imgui_function_table *(*)(uint32_t)>(GetProcAddress(rs,"ReShadeGetImGuiFunctionTable"));
    if(!gui || !gui(IMGUI_VERSION_NUM) || !register_addon(mod,rs))return false;
    wchar_t opt[2]{};DWORD len=GetEnvironmentVariableW(L"MUGISHADE_HOT_RELOAD",opt,2);
    if(len)hotReload=len==1 && opt[0]==L'1';
    else {wchar_t file[32768];DWORD n=GetModuleFileNameW(mod,file,DWORD(std::size(file)));
        if(n && n<std::size(file)){std::wstring flag(file,n);flag+=L".hotreload";auto attr=GetFileAttributesW(flag.c_str());hotReload=attr!=INVALID_FILE_ATTRIBUTES && !(attr&FILE_ATTRIBUTE_DIRECTORY);}}
    resident=mod;host=rs;readTraceOption();if(!activate(nullptr) && !hotReload){unregister_addon(mod,rs);return false;}
    register_event<addon_event::init_device>(deviceInit);register_event<addon_event::destroy_device>(deviceDestroy);
    register_event<addon_event::init_effect_runtime>(runtimeInit);register_event<addon_event::destroy_effect_runtime>(runtimeDestroy);
    register_event<addon_event::init_pipeline>([](device *d,pipeline_layout l,uint32_t n,const pipeline_subobject *s,pipeline p){Read read;pipeline_init(d,l,n,s,p);
    });
#define EVENT(e,fn) if constexpr(addon_event::e!=addon_event::reshade_present)register_event<addon_event::e>(&Forward<&MugiModule::e,decltype(MugiModule::e)>::run);
#include "module_events.inc"
#undef EVENT
    if(hotReload){register_event<addon_event::reshade_present>(frame);register_overlay(nullptr,panel);}
    else register_event<addon_event::reshade_present>(&Forward<&MugiModule::reshade_present,decltype(MugiModule::reshade_present)>::run);
    return true;
}
extern "C" __declspec(dllexport) void AddonUninit(HMODULE mod,HMODULE rs){
    unregister_addon(mod,rs);AcquireSRWLockExclusive(&gate);active.close();if(lease!=INVALID_HANDLE_VALUE){CloseHandle(lease);lease=INVALID_HANDLE_VALUE;}ReleaseSRWLockExclusive(&gate);
}
