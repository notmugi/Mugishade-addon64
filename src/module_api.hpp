#pragma once
#include <reshade.hpp>
#include "mugi_build.hpp" // generated compatibility fingerprint and build identifier

// Sole shared mutable data. Both banks belong to the resident add-on; each
// pointed-to object is created, accessed and freed only by its own DLL.
struct __declspec(uuid("b62afee1-5359-4d38-9599-de547ab89cef")) MugiSlot { void *value[2]{}; };
struct MugiModule {
    const char *build;
    bool (*prepare)(reshade::api::effect_runtime *) noexcept;
    void (*device_init)(reshade::api::device *);
    void (*device_destroy)(reshade::api::device *);
    void (*runtime_init)(reshade::api::effect_runtime *);
    void (*runtime_destroy)(reshade::api::effect_runtime *);
#define EVENT(e,fn) reshade::addon_event_traits<reshade::addon_event::e>::decl e;
#include "module_events.inc"
#undef EVENT
};
using MugiOpen=bool (*)(const char *,unsigned,HMODULE,HMODULE,MugiModule *);
