// D3D11 ReShade add-on. No game-memory hooks.
#include <reshade.hpp>
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <algorithm>
#include <vector>
#include <mutex>
#include <cstring>
#include <cstdio>
using namespace reshade;
using namespace reshade::api;
using Microsoft::WRL::ComPtr;

#include "module_api.hpp"
#include "shader_records.hpp"
#include "lighting_capture.hpp"
#include "cb_windows.hpp"
#include "scene_access.hpp"
#include "lw_bridge.hpp"
#include "spell_capture.hpp"
#include "spell_fragments.hpp"
#include "lw_inputs.hpp"
static constexpr const char *aoNames[]={"MUGI_XIV_AO_NORMAL","MUGI_XIV_AO_DECAL","MUGI_XIV_AO_WATER","MUGI_XIV_AO_CAMERA","MUGI_XIV_AO_DEPTH","MUGI_XIV_BEFORE_ACTORS"};
static constexpr const char *names[] = {"MUGI_XIV_GBUFFER0", "MUGI_XIV_GBUFFER1", "MUGI_XIV_GBUFFER2", "MUGI_XIV_GBUFFER3", "MUGI_XIV_GBUFFER4"};
struct Snapshot {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    UINT width=0,height=0;
    DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;
};
static bool supported(DXGI_FORMAT);
#include "source_inputs.hpp"
#include "frame_route.hpp"
#include "ao_target.hpp"
#include "family_target.hpp"
#include "family_plan.hpp"
#include "family_sources.hpp"
#include "native_visibility.hpp"
#include "water_trace.hpp"
#include "mist_sun.hpp"
struct __declspec(uuid("492c7d67-421f-46bf-9e58-75d66babef09")) Device {
    std::mutex lock;
    effect_runtime *runtime=nullptr;
    unsigned tracedFrames=0, transitions=0; UINT previousFamily=0; uintptr_t previousTarget=0; bool sawLighting=false, sawLater=false;
    ComPtr<ID3D11RenderTargetView> opaque; xiv::Links links; ComPtr<ID3D11ShaderResourceView> nativeDepth; PrivateVisibility vis; xiv::Surface sceneColor,sceneNormal,characterNormal; ComPtr<ID3D11DepthStencilView> characterZ; LightingCapture characterCopies; ComPtr<ID3D11ShaderResourceView> savedCharacterZ,pendingDepth; bool joinedGeometry=false,joinedColor=false,materialReady=false; xiv::Surface materialDiffuse,materialSpecular; 
    struct FamilyFrame { ComPtr<ID3D11RenderTargetView> target; ComPtr<ID3D11ShaderResourceView> depth,mistRows; xiv::Surface scene,diffuse,specular; bool preUIMist=false; bool attempted=false,actors=false,reflectionReady=false; } familyFrame;
    Snapshot reflMaterial[3]; LightingCapture reflCamera, mistCamera{true}; CompositeCapture mistWorld;
    SpellCapture spells; SpellFragments fragments; xiv::Surface spellScene; WaterTrace waterTrace; xiv::Surface tracePosition; bool mistThisFrame=false;
    struct SpellStats { unsigned frames=0, mist=0, secondary=0, bridge=0, actions=0, ps=0, scene=0, vs=0, target=0, kept=0, finished=0, bound=0; } spellStats;
    ULONGLONG nextSpellReport=0;
    MistSun sun; bool sunWanted=false;int lastSun=-1;ULONGLONG nextSun=0;
    FamilyTarget familyTarget; bool familyWanted=false;
    Snapshot beforeActors; ComPtr<ID3D11RenderTargetView> actorBatch; bool applyingActors=false;  xiv::Surface activeAO; bool nativeDone=false,nativeCall=false; FrameRoute route; int aoRoute=0;
    struct OpaqueTrace { unsigned draws=0,afterHUD=0,rtW=0,rtH=0,mips=0,samples=0,format=0,view=0,expectedW=0,expectedH=0; unsigned vpCount=0; float vpX=0,vpY=0,vpW=0,vpH=0; const char *reason="no tagged scene composite on immediate context"; } opaqueTrace;
    int uiState=0; uint32_t uiCRC=0;
    int runtimes=0, status=0;
    int failedSlot=-1; DXGI_FORMAT failedFormat=DXGI_FORMAT_UNKNOWN;
    const char *why="";
    bool wanted=false, aoWanted=false; SourceInputs ao; unsigned aoMask=0;
    command_list *immediate=nullptr;
    std::array<Snapshot,5> copies;
    std::array<ComPtr<ID3D11ShaderResourceView>,5> seen;
    void reset() { sun.reset();spellScene={};tracePosition={};mistThisFrame=false;familyFrame={};actorBatch.Reset();applyingActors=false;opaque.Reset();pendingDepth.Reset();sceneColor={};sceneNormal={};characterNormal={};characterZ.Reset();savedCharacterZ.Reset();joinedGeometry=joinedColor=materialReady=false;materialDiffuse={};materialSpecular={};links={};nativeDepth.Reset();activeAO={};nativeDone=nativeCall=false;route={};aoRoute=0;opaqueTrace={}; transitions=previousFamily=0; previousTarget=0; sawLighting=sawLater=false; uiState=0; uiCRC=0; ao.reset(); aoMask=0; status=0; seen={}; }
};
struct __declspec(uuid("f83656b3-4f83-4fbd-a16a-e934bb2974b2")) Runtime {
    ComPtr<ID3D11RenderTargetView> hudSRGB; uint64_t hudResource=0;
    LightwardenInputs lw;
    effect_technique refl{},mist{}; effect_uniform_variable mistReset{},mistDisplay{},sunCount{},sunStrength{}; uint64_t lastMist=0;
    std::vector<effect_uniform_variable> uniforms;
    std::array<ComPtr<ID3D11ShaderResourceView>,5> published;
    std::vector<effect_uniform_variable> aoUniforms;
    std::array<ComPtr<ID3D11ShaderResourceView>,6> aoPublished; effect_technique aoTech{};
    effect_technique inspector{}; bool customRaw=false;
    bool wantsRaw(effect_runtime *r) const { return customRaw || (inspector.handle && r->get_technique_state(inspector)); }
    effect_uniform_variable controls[3]{}; float lastControls[3]={}; unsigned controlLines=0;
    std::unordered_map<uint64_t,family::Entry> catalog; std::vector<effect_technique> candidates,strictAO; std::vector<uint64_t> lastEarly,lastSkipped; std::vector<family::Entry> enabled; family::Plan plan;
    std::unordered_map<uint64_t,effect_texture_variable> earlyProbes; uint64_t lastFailure=0;unsigned failureLines=0;bool consumed=false; int familyResult=0,lastFamily=-1;
    effect_texture_variable stockDepth{},filteredAO{}; effect_technique actorTech{},preUI{}, nativeTech{},characterTech{}; int lastUI=-1;
    int last=-1, lastAO=-1; unsigned traceLines=0,matLines=0,lastMat=~0u; char lastTrace[360]={}; bool owns=false;
};
// Only the resident Slot survives a generation. Never transfer an STL/COM owner,
// diagnostic string or callback pointer from one implementation to another.
static unsigned bank;
template<class T> static T *state(api_object *obj) {
    auto *slot=obj->get_private_data<MugiSlot>(); return slot?static_cast<T *>(slot->value[bank]):nullptr;
}
template<class T> static T *create(api_object *obj) {
    auto *slot=obj->get_private_data<MugiSlot>(); auto *value=new T(); slot->value[bank]=value; return value;
}
template<class T> static void destroy(api_object *obj) {
    auto &value=obj->get_private_data<MugiSlot>()->value[bank]; delete static_cast<T *>(value); value=nullptr;
}
static void device_init(device *d) { if(d->get_api()==device_api::d3d11) create<Device>(d); }
static void device_destroy(device *d) { if(d->get_api()==device_api::d3d11) destroy<Device>(d); }
static void runtime_init(effect_runtime *r) {
    if(auto s=state<Device>(r->get_device())) {
        auto rt=create<Runtime>(r); rt->owns=!GetModuleHandleW(L"ReshadeEffectShaderToggler.addon64") && !GetModuleHandleW(L"Lightwarden.addon64"); std::lock_guard guard(s->lock);
        s->fragments={};s->spells={};s->runtime=r; s->immediate=r->get_command_queue()->get_immediate_command_list(); ++s->runtimes; s->reset(); if(stageTrace)s->waterTrace.frames=6;
    }
}
static void runtime_destroy(effect_runtime *r) {
    if(auto rt=state<Runtime>(r)) {
        rt->lw.release(r);
        for(int i=0;i<std::size(aoNames);++i) if(rt->aoPublished[i]) r->update_texture_bindings(aoNames[i],{},{});
        for(int i=0;i<5;++i) if(rt->published[i]) r->update_texture_bindings(names[i],{},{});
        auto s=state<Device>(r->get_device()); std::lock_guard guard(s->lock);
        if(s->runtime==r) s->runtime=nullptr; --s->runtimes; s->wanted=s->aoWanted=false; s->ao={}; s->reset(); s->copies={}; destroy<Runtime>(r);
    }
}
// Only enumerate the full preset in active split mode. The ordinary (including
// Mugi-only) path just polls a small list of reviewed candidates at frame end.
static void planFamily(effect_runtime *r,Runtime *rt){
    rt->plan.clear();rt->consumed=false;rt->familyResult=0;
    if(!rt->owns || !std::any_of(rt->candidates.begin(),rt->candidates.end(),[&](auto t){return r->get_technique_state(t);}))return;
    rt->enabled.clear();r->enumerate_techniques(nullptr,[&](effect_runtime *,effect_technique t){if(!r->get_technique_state(t))return;
        auto it=rt->catalog.find(t.handle);rt->enabled.push_back(it!=rt->catalog.end()?it->second:family::Entry{t.handle,family::post,true});});rt->plan.build(rt->enabled);
}
static void reload(effect_runtime *r) {
    if(auto rt=state<Runtime>(r)) {
        rt->lastFailure=0;rt->failureLines=0;rt->catalog.clear();rt->candidates.clear();rt->strictAO.clear();rt->lastEarly.clear();rt->lastSkipped.clear();rt->earlyProbes.clear();
        rt->refl=r->find_technique("MugiSceneryReflections.fx","Mugi_Scenery_Reflections");
        rt->mist=r->find_technique("MugiGroundMist.fx","Mugi_Ground_Mist");
        rt->mistDisplay=r->find_uniform_variable("MugiGroundMist.fx","MugiDisplayInput");
        rt->mistReset=r->find_uniform_variable("MugiGroundMist.fx","MugiMistReset");rt->lastMist=0;
        FamilySources sources;
        if(rt->owns)r->enumerate_techniques(nullptr,[&](effect_runtime *,effect_technique t){char file[260]{},name[192]{};r->get_technique_effect_name(t,file);r->get_technique_name(t,name);
            family::Phase phase=family::post;int timeout=0;bool shot=true,hidden=false;
            r->get_annotation_int_from_technique(t,"timeout",&timeout,1);r->get_annotation_bool_from_technique(t,"hidden",&hidden,1);
            bool restricted=r->get_annotation_bool_from_technique(t,"enabled_in_screenshot",&shot,1)&&!shot;
            bool engineOnly=timeout>0 || restricted || strstr(file,".addonfx");
            char label[512]{};r->get_annotation_string_from_technique(t,"ui_label",label);
            bool strict=family::aoText(name)||family::aoText(label)||family::aoText(file);
            if(!strcmp(file,"MugiXeGTAO.fx")){phase=family::native;strict=strcmp(name,"Mugi_XeGTAO")!=0;} // private scheduler, not a third-party family rule
            else if(rt->refl.handle==t.handle){auto probe=r->find_texture_variable(file,"MugiReflDepth");strict=true;phase=family::blocked;
                if(probe.handle&&!engineOnly){phase=family::atmosphere;rt->earlyProbes.emplace(t.handle,probe);}}
            else if(rt->mist.handle==t.handle){auto probe=r->find_texture_variable(file,"MugiMistDepth");strict=true;phase=family::blocked;
                if(probe.handle && rt->mistReset.handle && !engineOnly){phase=family::atmosphere;rt->earlyProbes.emplace(t.handle,probe);}}
            else if(!hidden&&!engineOnly){
                auto k=family::kind(family::words(name)+family::words(label));auto fk=family::kind(family::words(file));
                if(k==family::unknown&&(family::aoText(name)||family::aoText(label)))k=family::geometry;
                if(fk==family::unknown&&family::aoText(file))fk=family::geometry;
                if(k==family::geometry || k==family::deferredSetup || (k==family::unknown&&fk==family::geometry)){
                    if(auto fx=sources.get(r,file,name)){if(k==family::unknown&&fx->techniques==1)k=fk;
                        phase=family::classify(name,k,*fx,hidden);
                        effect_texture_variable probe{};
                        if(phase==family::inspectDeferred){const auto reads=sources.reads(r,file,name,fx);
                            phase=!reads.known?family::blocked:reads.deferred?family::consumer:family::opaque;
                            if(stageTrace && r->get_technique_state(t)){char msg[540];snprintf(msg,sizeof msg,"Mugi pass bindings: %s@%s: %s",name,file,phase==family::opaque?"no deferred texture read":phase==family::consumer?"reads deferred texture":"unresolved; withheld");log::message(log::level::info,msg);}}
                        if(phase!=family::post&&phase!=family::blocked){for(auto &key:fx->depths){probe=r->find_texture_variable(file,key.c_str());if(probe.handle)break;}
                            if(!probe.handle)phase=family::post;
                            else rt->earlyProbes.emplace(t.handle,probe);}
                    }
                }
            }
            if(strict&&phase==family::post)phase=family::blocked;
            rt->catalog.emplace(t.handle,family::Entry{t.handle,phase,engineOnly,strict});
            if(strict)rt->strictAO.push_back(t);
            if(strict||phase==family::blocked||phase==family::opaque||phase==family::consumer)rt->candidates.push_back(t);
        });planFamily(r,rt);
        const char *controls[]={"constEffectRadius","constRadiusMultiplier","constFinalValuePower"};
        for(unsigned i=0;i<3;++i)rt->controls[i]=r->find_uniform_variable("MugiXeGTAO.fx",controls[i]);
        rt->actorTech=r->find_technique("MugiXeGTAO.fx","Mugi_ActorColor");
        rt->filteredAO=r->find_texture_variable("MugiXeGTAO.fx","mugi_srcFilteredOutput0");
        rt->stockDepth=r->find_texture_variable("MugiXeGTAO.fx","mugi_srcNDCDepth");
        rt->nativeTech=r->find_technique("MugiXeGTAO.fx","Mugi_NativeVisibility");
        rt->characterTech=r->find_technique("MugiXeGTAO.fx","Mugi_CharacterOpaque");
        rt->preUI=r->find_technique("MugiXeGTAO.fx","Mugi_AO_PreUI");
        rt->sunCount=r->find_uniform_variable("MugiGroundMist.fx","MugiSunCount");rt->sunStrength=r->find_uniform_variable("MugiGroundMist.fx","MistSunShadow");
        rt->lw.release(r); rt->lw.reset();rt->lw.spellWanted=r->find_texture_variable("MugiGroundMist.fx","MugiMistSpells").handle!=0;
        rt->uniforms.clear(); rt->aoUniforms.clear(); rt->aoTech=r->find_technique("MugiXeGTAO.fx","Mugi_XeGTAO");
        r->enumerate_uniform_variables(nullptr,[&](effect_runtime *,effect_uniform_variable u){
            char src[64]={}; format type;
            if(!r->get_annotation_string_from_uniform_variable(u,"source",src)) return;
            if(!strncmp(src,"mugi_lw_",8)||!strcmp(src,"mugi_xiv_environment")){rt->lw.subscribe(r,u,src);} else if(!strcmp(src,"mugi_capture_status") || !strcmp(src,"mugi_ao_status")) {
                r->get_uniform_variable_type(u,&type);
                if(type==format::r32_sint) (!strcmp(src,"mugi_capture_status") ? rt->uniforms : rt->aoUniforms).push_back(u);
            }
        });
        rt->inspector=r->find_technique("MugiBufferInspector.fx","MugiBufferInspector");
        auto own=r->find_uniform_variable("MugiBufferInspector.fx","MugiCaptureStatus");
        rt->customRaw=false;
        for(auto u:rt->uniforms) if(u.handle!=own.handle) rt->customRaw=true;
        auto s=state<Device>(r->get_device()); std::lock_guard guard(s->lock);
        s->aoWanted=rt->aoTech.handle && r->get_technique_state(rt->aoTech) && !rt->aoUniforms.empty();
    s->familyWanted=!rt->plan.early.empty();s->wanted=rt->wantsRaw(r);
        // Rebuilding handles is not a new presented frame. In particular, keep a
        // rejected first HUD and do not start a second temporal chain after reload.
        s->fragments={};s->spells={};auto route=s->route;auto ui=s->uiState;auto crc=s->uiCRC;s->reset();s->route=route;s->uiState=ui;s->uiCRC=crc;rt->last=-1;
    }
}
// Accept only float-sampleable, known color view types. Fail rather than silently
// decoding integer/depth, array, multisample, cropped or multi-mip views.
static bool supported(DXGI_FORMAT f) {
    switch(f) {
#define F(x) case DXGI_FORMAT_##x:
    F(R8_UNORM) F(R8_SNORM) F(R8G8_UNORM) F(R8G8_SNORM) F(R8G8B8A8_UNORM) F(R8G8B8A8_UNORM_SRGB) F(R8G8B8A8_SNORM)
    F(B8G8R8A8_UNORM) F(B8G8R8A8_UNORM_SRGB) F(R10G10B10A2_UNORM) F(R11G11B10_FLOAT)
    F(R16_FLOAT) F(R16_UNORM) F(R16_SNORM) F(R16G16_FLOAT) F(R16G16_UNORM) F(R16G16_SNORM)
    F(R16G16B16A16_FLOAT) F(R16G16B16A16_UNORM) F(R16G16B16A16_SNORM) F(R32_FLOAT) F(R32G32_FLOAT) F(R32G32B32A32_FLOAT) return true;
#undef F
    default: return false;
    }
}
// Thread-local scope distinguishes our private render_technique call from present
// or another add-on rendering. Never call into ReShade with Device::lock held.
static thread_local effect_runtime *inPreUI=nullptr;
static thread_local bool stackCall=false;
// ReShade draw callbacks precede the game's draw. Arm at the opaque composite, then
// execute at the following command boundary, when RT0 contains the original draw.
static void afterOpaque(command_list *cmd){
    if(inPreUI)return;auto s=state<Device>(cmd->get_device());if(!s)return;
    std::unique_lock lock(s->lock);if(cmd!=s->immediate || !s->opaque)return;
    auto target=std::move(s->opaque);auto r=s->runtime;auto rt=r?state<Runtime>(r):nullptr;
    if(!rt || !rt->owns || !r->get_effects_state() || !r->get_technique_state(rt->aoTech))return;
    UINT w,h;r->get_screenshot_width_and_height(&w,&h);
    s->aoMask=s->ao.prepare(reinterpret_cast<ID3D11DeviceContext *>(cmd->get_native()),w,h);
    if(!s->aoMask || !rt->preUI.handle){s->aoRoute=1;return;} // a later authorized before-VFX draw may have fresh inputs
    if(!s->route.claimAO())return;s->aoRoute=1;
    auto tech=s->joinedGeometry && rt->characterTech.handle?rt->characterTech:rt->preUI;lock.unlock();inPreUI=r;preserveCBWindows(reinterpret_cast<ID3D11DeviceContext *>(cmd->get_native()),[&]{r->render_technique(tech,cmd,{reinterpret_cast<uint64_t>(target.Get())});});inPreUI=nullptr;
}
// Called before the first non-member command. Never defer to final color/present.
static void finishActors(command_list *cmd){
    if(inPreUI)return;auto s=state<Device>(cmd->get_device());if(!s)return;std::unique_lock lock(s->lock);
    if(cmd!=s->immediate || !s->actorBatch)return;auto target=std::move(s->actorBatch);auto r=s->runtime;auto rt=r?state<Runtime>(r):nullptr;
    if(!rt || !rt->owns || !rt->actorTech.handle || s->route.hudSeen || !r->get_effects_state() || !r->get_technique_state(rt->aoTech))return;
    s->applyingActors=true;lock.unlock();inPreUI=r;preserveCBWindows(reinterpret_cast<ID3D11DeviceContext *>(cmd->get_native()),[&]{r->render_technique(rt->actorTech,cmd,{reinterpret_cast<uint64_t>(target.Get())});});inPreUI=nullptr;lock.lock();s->applyingActors=false;
}
// Null render_effects updates frame/input uniforms once and consumes the normal
// present stack. Individual technique calls do neither. Never toggle a preset.
static thread_local bool familyCall=false,familyRendered=false,depthBound=false;
static thread_local uint64_t expectedFamily=0;
static thread_local effect_texture_variable dispatchProbe{};
static thread_local resource_view previousDepth{},previousGamma{},privateDepth{};
static void restoreFamilyDepth(effect_runtime *r){if(depthBound){r->update_texture_bindings("DEPTH",previousDepth,previousGamma);depthBound=false;}}
static void consume(effect_runtime *r,Runtime *rt,command_list *cmd){if(!rt->consumed){rt->consumed=true;r->render_effects(cmd,{},{});}}
// Called only inside a private family render scope (current depth and target).
static bool drawMist(effect_runtime *r,Runtime *rt,command_list *cmd,Device *s,ID3D11ShaderResourceView *rows,ID3D11ShaderResourceView *before,resource_view output={},resource_view gamma={}){
    auto &target=s->familyTarget;
    if(!rows || !s->ao.compositeNormal || !before || !target.current.view || !r->get_technique_state(rt->mist))return false;
    rt->lw.publish(r,cmd);if(!rt->lw.mistAllowed)return false;
    int reset=!rt->lastMist || GetTickCount64()-rt->lastMist>250;
    r->set_uniform_value_int(rt->mistReset,&reset,1);
    if(rt->lw.spellWanted)s->spellScene=s->sceneColor;
    auto ctx=reinterpret_cast<ID3D11DeviceContext *>(cmd->get_native());
    auto key=!reset && s->spellScene.resource?rt->lw.spellKey:SpellCapture::Key{};
    auto emitters=rt->lw.spellWanted?s->fragments.binding(key):nullptr;
    if(emitters)++s->spellStats.bound;
    if(rt->lw.spellWanted && !emitters)emitters=s->spells.binding(ctx); // explicit inactive texture
    if(rt->lw.spellWanted && !emitters)return false;
    if(rt->sunCount.handle){int count=int(s->sun.count);r->set_uniform_value_int(rt->sunCount,&count,1);}
    const char *names[]={"MUGI_MIST_SUN_DEPTH","MUGI_MIST_SUN_ROWS","MUGI_MIST_SPELLS","MUGI_MIST_CAMERA","MUGI_MIST_NORMAL","MUGI_MIST_PRE","MUGI_MIST_NOW"};
    ID3D11ShaderResourceView *views[]={s->sun.atlas.Get(),s->sun.count?s->sun.rows.Get():nullptr,emitters,rows,s->ao.compositeNormal.Get(),before,target.current.view.Get()};
    for(size_t i=0;i<std::size(views);++i)r->update_texture_bindings(names[i],{(uint64_t)views[i]},{});
    dispatchProbe=rt->earlyProbes.at(rt->mist.handle);expectedFamily=rt->mist.handle;familyRendered=false;
    if(rt->mistDisplay.handle)r->set_uniform_value_int(rt->mistDisplay,output.handle?1:0);
    if(!output.handle){output={(uint64_t)target.rt.Get()};gamma={(uint64_t)target.srgb.Get()};}
    r->render_technique(rt->mist,cmd,output,gamma);
    restoreFamilyDepth(r); // also unwind a partial/pending permutation
    for(auto name:names)r->update_texture_bindings(name,{},{});
    return familyRendered;
}
static void finishFamily(command_list *cmd){
    if(inPreUI)return;auto s=state<Device>(cmd->get_device());if(!s)return;std::unique_lock lock(s->lock);auto &f=s->familyFrame;
    if(cmd!=s->immediate || !f.target || !f.actors)return;auto target=std::move(f.target);auto r=s->runtime;auto rt=state<Runtime>(r);
    if(s->route.hudSeen || !r->get_effects_state())return;
    auto ctx=reinterpret_cast<ID3D11DeviceContext *>(cmd->get_native());UINT w,h;r->get_screenshot_width_and_height(&w,&h);
    if(!s->familyTarget.assemble(ctx,target.Get(),w,h)){rt->familyResult=5;return;}auto depth=f.depth;s->route.familyRan=true;lock.unlock();inPreUI=r;consume(r,rt,cmd);familyCall=true;privateDepth={reinterpret_cast<uint64_t>(depth.Get())};
    auto &ft=s->familyTarget;bool mistPlanned=false,geometry=false,complete=true;
    uint64_t failed=0;const char *why="disabled after frame planning";preserveCBWindows(ctx,[&]{for(auto id:rt->plan.early){
        // Scenery reflections are a geometry consumer too; never run them on mist.
        if(id==rt->mist.handle){mistPlanned=true;continue;}
        if(!r->get_technique_state({id})){failed=id;complete=false;break;}
        const bool reflect=id==rt->refl.handle;
        const char *reflectionNames[]={"MUGI_REFL_G0","MUGI_REFL_G1","MUGI_REFL_G4","MUGI_REFL_CAMERA","MUGI_REFL_PRE","MUGI_REFL_NOW"};
        if(reflect){if(!f.reflectionReady)continue;
            ID3D11ShaderResourceView *views[]={s->reflMaterial[0].view.Get(),s->reflMaterial[1].view.Get(),s->reflMaterial[2].view.Get(),s->reflCamera.cameraRows(),s->familyTarget.before.view.Get(),s->familyTarget.current.view.Get()};
            for(size_t i=0;i<std::size(views);++i)r->update_texture_bindings(reflectionNames[i],{(uint64_t)views[i]},{});}
        dispatchProbe=rt->earlyProbes.at(id);expectedFamily=id;familyRendered=false;r->render_technique({id},cmd,{reinterpret_cast<uint64_t>(s->familyTarget.rt.Get())},{reinterpret_cast<uint64_t>(s->familyTarget.srgb.Get())});
        if(reflect){for(auto name:reflectionNames)r->update_texture_bindings(name,{},{});if(!familyRendered)continue;}
        if(!familyRendered){why="not rendered with the required opaque depth (loading or binding mismatch)";failed=id;complete=false;break;}geometry=true;}
        if(complete && geometry)complete=ft.commit(ctx,target.Get(),rt->plan.opaqueAO);
        if(!complete || !mistPlanned)return;
        rt->lw.publish(r,cmd);
        f.preUIMist=rt->lw.mistAllowed && f.mistRows && r->get_technique_state(rt->mist);

    });
    if(failed && failed!=rt->lastFailure && rt->failureLines++<16){char file[260]{},tech[192]{},line[660];r->get_technique_effect_name({failed},file);r->get_technique_name({failed},tech);snprintf(line,sizeof line,"Mugi opaque: %s@%s %s; scene %ux%u DXGI %u; no RGB commit",tech,file,why,w,h,unsigned(s->familyTarget.format));log::message(log::level::info,line);}rt->lastFailure=failed;
    rt->familyResult=!complete?1:s->mistThisFrame?7:geometry?2:8;privateDepth={};dispatchProbe={};expectedFamily=0;familyCall=false;inPreUI=nullptr;
}
static void postFamily(effect_runtime *r,Runtime *rt,command_list *cmd,resource_view target,resource_view srgb){
    consume(r,rt,cmd);if(!r->get_effects_state())return;
    for(auto id:rt->plan.late)if(r->get_technique_state({id}))r->render_technique({id},cmd,target,srgb);
}
// One late dispatcher for both boundaries. The caller has already claimed the
// frame; the null present sink is still used on ambiguous/unsupported frames.
static void drawLate(effect_runtime *r,Runtime *rt,command_list *cmd,ID3D11RenderTargetView *target,ID3D11RenderTargetView *srgb){
    auto ctx=reinterpret_cast<ID3D11DeviceContext *>(cmd->get_native());inPreUI=r;stackCall=true;
        preserveCBWindows(ctx,[&]{resource_view dest{reinterpret_cast<uint64_t>(target)},gamma{reinterpret_cast<uint64_t>(srgb)};
            auto s=state<Device>(r->get_device());auto &f=s->familyFrame;
            if(f.preUIMist && !s->mistThisFrame && (s->route.hudClaimed || s->route.noHUD) && r->get_effects_state()){
                f.preUIMist=false;familyCall=true;privateDepth={(uint64_t)f.depth.Get()};
                s->mistThisFrame=drawMist(r,rt,cmd,s,f.mistRows.Get(),s->familyTarget.before.view.Get(),dest,gamma);
                familyCall=false;privateDepth={};expectedFamily=0;dispatchProbe={};
                rt->lastMist=s->mistThisFrame?GetTickCount64():0;if(s->mistThisFrame)rt->familyResult=s->route.hudClaimed?9:10;
            }
            if(rt->plan.split)postFamily(r,rt,cmd,dest,gamma);
            else if(std::any_of(rt->strictAO.begin(),rt->strictAO.end(),[&](auto t){return r->get_technique_state(t);})){
                // A toggle/preset switch after frame planning must not get even one late AO draw.
                planFamily(r,rt);postFamily(r,rt,cmd,dest,gamma);
            }else r->render_effects(cmd,dest,gamma);
        });
    stackCall=false;inPreUI=nullptr;
}
static bool lateViews(ID3D11Device *dev,ID3D11Resource *image,DXGI_FORMAT fmt,ComPtr<ID3D11RenderTargetView> &plain,ComPtr<ID3D11RenderTargetView> &gamma){
    DXGI_FORMAT g;
    switch(fmt){case DXGI_FORMAT_R8G8B8A8_UNORM:case DXGI_FORMAT_R8G8B8A8_TYPELESS:fmt=DXGI_FORMAT_R8G8B8A8_UNORM;g=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;break;
    case DXGI_FORMAT_B8G8R8A8_UNORM:case DXGI_FORMAT_B8G8R8A8_TYPELESS:fmt=DXGI_FORMAT_B8G8R8A8_UNORM;g=DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;break;default:return false;}
    D3D11_RENDER_TARGET_VIEW_DESC v{};v.ViewDimension=D3D11_RTV_DIMENSION_TEXTURE2D;v.Format=fmt;
    if(!plain && FAILED(dev->CreateRenderTargetView(image,&v,&plain)))return false;
    v.Format=g;return SUCCEEDED(dev->CreateRenderTargetView(image,&v,gamma.ReleaseAndGetAddressOf()));
}
static void flushMasks(command_list *cmd);
static void computeBoundary(command_list *cmd){if(inPreUI)return;finishActors(cmd);flushMasks(cmd);auto s=state<Device>(cmd->get_device());if(!s)return;
    std::unique_lock lock(s->lock);if(cmd!=s->immediate)return;
    if(s->familyFrame.actors && s->familyFrame.target && xiv::usesScene(reinterpret_cast<ID3D11DeviceContext *>(cmd->get_native()),s->familyFrame.scene.resource.Get(),true)){lock.unlock();finishFamily(cmd);lock.lock();}
    if(!s->opaque)return;
    if(xiv::usesScene(reinterpret_cast<ID3D11DeviceContext *>(cmd->get_native()),s->sceneColor.resource.Get(),true)){lock.unlock();afterOpaque(cmd);}}
static bool compute(command_list *c,uint32_t x,uint32_t y,uint32_t z){computeBoundary(c);if(inPreUI || !x || !y || !z)return false;
    auto s=state<Device>(c->get_device());if(!s)return false;std::lock_guard lock(s->lock);
    if(!s->aoWanted || !s->runtime || s->runtimes!=1 || c!=s->immediate)return false;
    auto ctx=reinterpret_cast<ID3D11DeviceContext *>(c->get_native());ComPtr<ID3D11ComputeShader> cs;ctx->CSGetShader(&cs,nullptr,nullptr);
    xiv::Signature sig{};UINT n=sizeof sig;if(!cs)return false;
    if(FAILED(cs->GetPrivateData(__uuidof(xiv::Signature),&n,&sig)) || n!=sizeof sig){
        if(s->links.depth.resource){ // Only inspect writable bindings while following an AO chain.
            ID3D11UnorderedAccessView *u[D3D11_1_UAV_SLOT_COUNT]={};ComPtr<ID3D11Device> dev;ctx->GetDevice(&dev);
            UINT count=dev->GetFeatureLevel()>=D3D_FEATURE_LEVEL_11_1?D3D11_1_UAV_SLOT_COUNT:D3D11_PS_CS_UAV_REGISTER_COUNT;
            ctx->CSGetUnorderedAccessViews(0,count,u);for(UINT k=0;k<count;++k)if(u[k]){ComPtr<ID3D11Resource> dst;u[k]->GetResource(&dst);s->links.written(dst.Get());u[k]->Release();}
        }return false;
    }
    ComPtr<ID3D11Predicate> pred;BOOL val;ctx->GetPredication(&pred,&val);if(pred){s->links={};return false;}
    ComPtr<ID3D11ShaderResourceView> read;ComPtr<ID3D11UnorderedAccessView> write;ctx->CSGetShaderResources(sig.input,1,&read);ctx->CSGetUnorderedAccessViews(sig.out,1,&write);
    s->activeAO={};s->nativeDone=false;
    if(sig.role==xiv::prefilter){UINT w,h;s->runtime->get_screenshot_width_and_height(&w,&h);
        s->nativeDepth=s->ao.matrices.copyRawDepth(ctx,read.Get(),w,h);
        if(!s->nativeDepth){s->links={};return false;}}
    xiv::Surface edge,sceneNormal;
    if(sig.role==xiv::mainAO){ComPtr<ID3D11ShaderResourceView> n;ctx->CSGetShaderResources(sig.normal,1,&n);sceneNormal=xiv::srv(n.Get());ComPtr<ID3D11UnorderedAccessView> v;ctx->CSGetUnorderedAccessViews(sig.edge,1,&v);edge=xiv::uav(v.Get());}
    if(sig.role==xiv::denoise){ComPtr<ID3D11ShaderResourceView> v;ctx->CSGetShaderResources(sig.edge,1,&v);edge=xiv::srv(v.Get());}
    s->links.dispatch(sig.role,xiv::srv(read.Get()),xiv::uav(write.Get()),edge,sceneNormal);return false;
}
static void writeBoundary(command_list *c,resource dest,resource source={}){if(inPreUI)return;auto s=state<Device>(c->get_device());if(!s)return;
    std::unique_lock lock(s->lock);if(c!=s->immediate)return;
    if(s->actorBatch && (dest.handle==reinterpret_cast<uint64_t>(s->sceneColor.resource.Get()) || source.handle==reinterpret_cast<uint64_t>(s->sceneColor.resource.Get()))){lock.unlock();finishActors(c);lock.lock();}
    if(s->familyFrame.actors && s->familyFrame.target && (dest.handle==reinterpret_cast<uint64_t>(s->familyFrame.scene.resource.Get()) || source.handle==reinterpret_cast<uint64_t>(s->familyFrame.scene.resource.Get()))){lock.unlock();finishFamily(c);lock.lock();}
    if(s->ao.pendingMasks() && s->runtime){UINT w,h;s->runtime->get_screenshot_width_and_height(&w,&h);s->ao.flushMasks(reinterpret_cast<ID3D11DeviceContext *>(c->get_native()),w,h);}
    auto dst=reinterpret_cast<ID3D11Resource *>(dest.handle);s->links.written(dst);
    if(dst && dst==s->characterNormal.resource.Get()){s->characterZ.Reset();s->characterNormal={};s->savedCharacterZ.Reset();}
    else if(s->characterZ){ComPtr<ID3D11Resource> z;s->characterZ->GetResource(&z);if(dst==z.Get()){
        // Events here are BEFORE the write. Retain the last geometry depth even if XIV clears/reuses its DSV before composite.
        if(s->runtime && s->route.canArm() && !s->opaque && !s->familyFrame.attempted){UINT w,h;s->runtime->get_screenshot_width_and_height(&w,&h);
            s->savedCharacterZ=s->characterCopies.copyCharacterDepth(reinterpret_cast<ID3D11DeviceContext *>(c->get_native()),s->characterZ.Get(),w,h);}
        s->characterZ.Reset();}}
    // Unrelated uploads/copies between opaque draws do not close the color batch.
    auto color=reinterpret_cast<uint64_t>(s->sceneColor.resource.Get());if(s->opaque && (color==dest.handle || color==source.handle)){lock.unlock();afterOpaque(c);}}
static bool copyCmd(command_list *c,resource src,resource d){writeBoundary(c,d,src);return false;}
static bool copyRegion(command_list *c,resource src,uint32_t,const subresource_box *,resource d,uint32_t,const subresource_box *,filter_mode){writeBoundary(c,d,src);return false;}
static bool resolveCmd(command_list *c,resource src,uint32_t,const subresource_box *,resource d,uint32_t,uint32_t,uint32_t,uint32_t,format){writeBoundary(c,d,src);return false;}
static bool updateRegion(command_list *c,const subresource_data &,resource d,uint32_t,const subresource_box *){writeBoundary(c,d);return false;}
template<class T> static bool clearUAV(command_list *c,resource_view v,const T *,uint32_t,const rect *){if(!inPreUI)writeBoundary(c,c->get_device()->get_resource_from_view(v));return false;}
static bool depthClear(command_list *c,resource_view v,const float *depth,const uint8_t *,uint32_t,const rect *){if(depth && !inPreUI)writeBoundary(c,c->get_device()->get_resource_from_view(v));return false;}
static void secondary(command_list *c,command_list *){if(inPreUI)return;finishActors(c);finishFamily(c);flushMasks(c);afterOpaque(c);auto s=state<Device>(c->get_device());if(s){std::lock_guard lock(s->lock);if(c==s->immediate){s->route.secondary=true;s->links={};s->characterZ.Reset();s->characterNormal={};s->savedCharacterZ.Reset();}}}
static void inspectRaw(Device *,ID3D11DeviceContext *,UINT);
template<class Replay> static bool capture(command_list *cmd,Replay replay) {
    if(inPreUI) return false;
    auto s=state<Device>(cmd->get_device()); if(!s) return false;
    std::unique_lock guard(s->lock);
    if(cmd!=s->immediate || s->runtimes!=1 || !s->runtime) return false;
    auto ctx=reinterpret_cast<ID3D11DeviceContext *>(cmd->get_native());
    ComPtr<ID3D11PixelShader> ps; ctx->PSGetShader(&ps,nullptr,nullptr);
    UINT index=0,sz=sizeof(index);
    UINT pass=0,passSize=sizeof pass;if(ps)ps->GetPrivateData(__uuidof(OpaqueTag),&passSize,&pass);
    if(s->opaque){
        // Bind/viewport/shader changes draw no pixels. Inspect the actual next draw instead.
        ComPtr<ID3D11RenderTargetView> target;ctx->OMGetRenderTargets(1,&target,nullptr);
        if(pass==1 && s->sceneColor.same(xiv::rtv(target.Get()))){s->joinedColor=true;return false;}
        if(xiv::usesScene(ctx,s->sceneColor.resource.Get(),false)){guard.unlock();afterOpaque(cmd);guard.lock();}
    }
    if(!s->opaque && pass==2 && (s->aoWanted || (s->familyWanted && !s->familyFrame.attempted)) && s->route.canArm()){
        ComPtr<ID3D11RenderTargetView> n;ComPtr<ID3D11DepthStencilView> z;ctx->OMGetRenderTargets(1,&n,&z);
        ComPtr<ID3D11Predicate> pred;BOOL value;ctx->GetPredication(&pred,&value);if(!pred && z){s->savedCharacterZ.Reset();s->characterNormal=xiv::rtv(n.Get());s->characterZ=std::move(z);}
    }
    if(!s->opaque && s->aoWanted && s->route.canArm() && (ps || s->ao.pendingMasks())) {
        UINT bits=0,n=sizeof(bits),w,h;s->runtime->get_screenshot_width_and_height(&w,&h);
        if(ps && FAILED(ps->GetPrivateData(__uuidof(GroupTag),&n,&bits)))bits=0;
        s->ao.flushMasks(ctx,w,h,bits);
        if(bits&15)s->ao.group(ctx,bits,w,h);

    }
    xiv::Signature sig{};UINT sigSize=sizeof sig;
    auto touchesFamily=[&]{auto &f=s->familyFrame;return f.actors && f.target && xiv::usesScene(ctx,f.scene.resource.Get(),false);};
    if(!ps){guard.unlock();finishActors(cmd);guard.lock();if(touchesFamily()){guard.unlock();finishFamily(cmd);}return false;}
    if(FAILED(ps->GetPrivateData(__uuidof(xiv::Signature),&sigSize,&sig)) || sigSize!=sizeof sig)sig={};
    if(sig.role==xiv::directionalShadow && s->sunWanted && !s->route.hudSeen){UINT w,h;s->runtime->get_screenshot_width_and_height(&w,&h);s->sun.capture(ctx,sig,w,h);}
    bool tagged=SUCCEEDED(ps->GetPrivateData(__uuidof(ShaderTag),&sz,&index)) && sz==sizeof index;
    UINT uiCRC=0;bool uiMatch=tagged && index>=uiBase && index<stageBase;
    if(uiMatch)uiCRC=uiShaders[index-uiBase].crc;
    else if(s->route.seekingHUD() && !tagged && sig.role==xiv::unknown){UINT size=sizeof uiCRC;
        if(SUCCEEDED(ps->GetPrivateData(__uuidof(xiv::UiStage),&size,&uiCRC))){ComPtr<ID3D11VertexShader> vs;ctx->VSGetShader(&vs,nullptr,nullptr);UINT marker=0;uiMatch=vs && SUCCEEDED(vs->GetPrivateData(__uuidof(xiv::UiStage),&size,&marker)) && marker==1;}}
    auto &ff=s->familyFrame;
    if(ff.target){ComPtr<ID3D11RenderTargetView> t;ctx->OMGetRenderTargets(1,&t,nullptr);
        bool member=pass==1 && sig.role==xiv::materialLighting && ff.scene.same(xiv::rtv(t.Get())) && LightingCapture::unconditional(ctx) && ff.diffuse.same(xiv::psSurface(ctx,sig.diffuse)) && ff.specular.same(xiv::psSurface(ctx,sig.specular));
        if(member && !ff.actors && !s->route.hudSeen){UINT w,h;s->runtime->get_screenshot_width_and_height(&w,&h);
            ff.actors=SourceInputs::copyScene(ctx,t.Get(),s->familyTarget.before,w,h);state<Runtime>(s->runtime)->familyResult=ff.actors?4:5;if(!ff.actors)ff.target.Reset();}
        else if(!member && touchesFamily()){guard.unlock();finishActors(cmd);finishFamily(cmd);guard.lock();}
    }
    if(s->materialReady && pass==1 && sig.role==xiv::materialLighting && !s->route.hudSeen){
        ComPtr<ID3D11RenderTargetView> target;ctx->OMGetRenderTargets(1,&target,nullptr);
        if(s->sceneColor.same(xiv::rtv(target.Get())) && LightingCapture::unconditional(ctx) &&
           s->materialDiffuse.same(xiv::psSurface(ctx,sig.diffuse)) && s->materialSpecular.same(xiv::psSurface(ctx,sig.specular))){
            if(s->actorBatch)return false; // let the original draw finish into the game target
            UINT w,h;s->runtime->get_screenshot_width_and_height(&w,&h);
            if(SourceInputs::copyScene(ctx,target.Get(),s->beforeActors,w,h)){s->actorBatch=std::move(target);return false;}
        }
    }
    if(s->actorBatch){guard.unlock();finishActors(cmd);guard.lock();}
    // A command list elsewhere in the frame does not invalidate these private
    // moments. Only inspect immediate draws, with live PS/VS, camera, scene RTV,
    // viewport and blend checks. Keep the stricter HUD/preset routing unchanged.
    bool effectPS=tagged && index>=stageBase && index-stageBase<std::size(stageMarkers) && stageMarkers[index-stageBase].family==1;
    if(effectPS)++s->spellStats.ps;
    if((s->mistThisFrame || ((ff.target || ff.preUIMist) && ff.mistRows)) && s->spellScene.resource && !s->route.hudSeen && effectPS){
        ++s->spellStats.scene;
        ComPtr<ID3D11VertexShader> vs;ctx->VSGetShader(&vs,nullptr,nullptr);UINT marker=0,bytes=sizeof marker;
        if(vs && SUCCEEDED(vs->GetPrivateData(__uuidof(SpellModelTag),&bytes,&marker)) && bytes==sizeof marker && marker>=1 && marker<=3){
            ++s->spellStats.vs;auto &lw=state<Runtime>(s->runtime)->lw;ComPtr<ID3D11RenderTargetView> rt;ctx->OMGetRenderTargets(1,&rt,nullptr);
            UINT w,h,n;D3D11_VIEWPORT vp{};const char *why=nullptr;s->runtime->get_screenshot_width_and_height(&w,&h);
            if(sceneRT0(rt.Get(),w,h) && LightingCapture::unconditional(ctx) && s->spellScene.same(xiv::rtv(rt.Get())) && sceneCoverage(ctx,w,h,vp,n,why) && n==1 && vp.MinDepth==0 && vp.MaxDepth==1){++s->spellStats.target;
               if(s->fragments.capture(ctx,ps.Get(),index-stageBase,marker,w,h,s->mistCamera.cameraRows(),lw.spellKey,replay)){++s->spellStats.kept;return true;}}
        }
    }
    if(s->waterTrace.frames && !uiMatch && !s->route.hudSeen && !s->route.secondary && sig.role==xiv::unknown)s->waterTrace.observe(ctx,s->tracePosition,ff.diffuse,ff.specular,ff.scene,s->route.familyRan,s->mistThisFrame);
    if(!tagged && sig.role==xiv::unknown && !uiMatch)return false;
    if(!s->opaque && !s->materialReady && s->aoWanted && !s->route.hudSeen && (sig.role==xiv::lighting || sig.role==xiv::composite)){
        ComPtr<ID3D11ShaderResourceView> src;ctx->PSGetShaderResources(sig.occ,1,&src);auto key=xiv::srv(src.Get());
        if(s->links.consumed(key)){
            // An occlusion image can be shared across views. Require the same normal
            // image used by the AO producer; lighting also declares its raw depth.
            ComPtr<ID3D11ShaderResourceView> n,z;ctx->PSGetShaderResources(sig.normal,1,&n);
            if(sig.role==xiv::lighting)ctx->PSGetShaderResources(sig.input,1,&z);
            auto depth=xiv::srv(z.Get());if(!s->links.sceneMatches(xiv::srv(n.Get()),sig.role==xiv::lighting?&depth:nullptr))return false;
            ComPtr<ID3D11Predicate> predicate;BOOL value;ctx->GetPredication(&predicate,&value);if(predicate)return false;
            // Never mix the older scene-color route and native occlusion in one frame.
            if(s->route.aoTried && !s->nativeDone)return false;
            auto r=s->runtime;auto rt=state<Runtime>(r);if(!rt || !rt->owns || !rt->nativeTech.handle || !r->get_effects_state() || !r->get_technique_state(rt->aoTech))return false;
            if(!s->activeAO.same(key)){
                UINT w,h;r->get_screenshot_width_and_height(&w,&h);s->aoRoute=1;
                if(!s->ao.composite(ctx,sig.normal,w,h,nullptr,sig.camera,sig.view,sig.inverse) || !s->vis.seed(ctx,src.Get(),w,h))return false;
                s->aoMask=s->ao.prepare(ctx,w,h);if(!s->aoMask || !s->route.claimAO())return false;
                auto out=s->vis.target;auto tech=rt->nativeTech;s->nativeCall=true;guard.unlock();inPreUI=r;
                preserveCBWindows(ctx,[&]{r->render_technique(tech,cmd,{reinterpret_cast<uint64_t>(out.Get())});});inPreUI=nullptr;guard.lock();s->nativeCall=false;
                if(!s->nativeDone)return false;s->activeAO=key;
            }
            guard.unlock();s->vis.substitute(ctx,sig.occ,src.Get(),replay);return true; // issued exactly one original draw
        }
    }
    if(!s->opaque && (s->aoWanted || (s->familyWanted && !ff.attempted)) && !s->route.aoTried && sig.role==xiv::composite){
        auto &tr=s->opaqueTrace;++tr.draws;
        if(!s->route.canArm()){++tr.afterHUD;tr.reason="HUD gate already closed";}
        else {
            UINT w,h;s->runtime->get_screenshot_width_and_height(&w,&h);tr.expectedW=w;tr.expectedH=h;
            ComPtr<ID3D11RenderTargetView> target;ctx->OMGetRenderTargets(1,&target,nullptr);
            D3D11_TEXTURE2D_DESC d{};ComPtr<ID3D11Texture2D> t;SourceInputs::desc(target.Get(),w,h,t,d);
            tr.rtW=d.Width;tr.rtH=d.Height;tr.samples=d.SampleDesc.Count;tr.mips=d.MipLevels;
            D3D11_RENDER_TARGET_VIEW_DESC v{};if(target)target->GetDesc(&v);tr.format=v.Format;tr.view=v.ViewDimension;
            D3D11_VIEWPORT vp{};bool covers=sceneCoverage(ctx,w,h,vp,tr.vpCount,tr.reason);tr.vpX=vp.TopLeftX;tr.vpY=vp.TopLeftY;tr.vpW=vp.Width;tr.vpH=vp.Height;
            ComPtr<ID3D11Predicate> pred;BOOL value;ctx->GetPredication(&pred,&value);
            if(!covers){} // reason supplied by sceneCoverage
            else if(!sceneRT0(target.Get(),w,h))tr.reason="RT0 view/layout";
            else if(pred)tr.reason="predication";
            else if(s->ao.composite(ctx,sig.normal,w,h,&tr.reason,sig.camera,sig.view,sig.inverse)){s->sceneColor=xiv::rtv(target.Get());s->sceneNormal=xiv::psSurface(ctx,sig.normal);
                if(s->characterNormal.same(s->sceneNormal))s->pendingDepth=s->savedCharacterZ?s->savedCharacterZ.Get():s->characterCopies.copyCharacterDepth(ctx,s->characterZ.Get(),w,h);
                s->joinedGeometry=s->characterNormal.same(s->sceneNormal) && s->pendingDepth;
                auto r=s->runtime;auto rt=state<Runtime>(r);
                bool seedFamily=false;
                if(s->familyWanted && !ff.attempted && !s->route.familyRan && s->joinedGeometry){ff.diffuse=xiv::psSurface(ctx,sig.diffuse);ff.specular=xiv::psSurface(ctx,sig.specular);
                    if(ff.diffuse.resource && ff.specular.resource){ff.attempted=seedFamily=true;ff.scene=s->sceneColor;ff.target=target;ff.depth=s->pendingDepth;rt->familyResult=3;}}
                // Capture the joined family camera from its own world draw.
                if(seedFamily && rt->mist.handle && std::find(rt->plan.early.begin(),rt->plan.early.end(),rt->mist.handle)!=rt->plan.early.end() &&
                   r->get_effects_state() && r->get_technique_state(rt->mist) && s->mistCamera.copyCamera(ctx,sig.camera,sig.view,sig.inverse,tagged && index<std::size(layouts) && CompositeCapture::layoutFor(layouts[index])))
                    {ff.mistRows=s->mistCamera.cameraRows();if(rt->lw.spellWanted){rt->lw.publish(r,cmd);if(rt->lw.mistAllowed)s->spellScene=ff.scene;}}
                if(seedFamily && s->waterTrace.frames && tagged && index<std::size(layouts))if(auto l=CompositeCapture::layoutFor(layouts[index]))s->tracePosition=xiv::psSurface(ctx,l->depth);
                // Snapshot the exact background draw being replayed below. The generic raw
                // inspector runs later in this callback and need not represent this view.
                if(seedFamily && tagged && index<std::size(layouts) && layouts[index].slots[0]==sig.normal && rt->refl.handle && r->get_technique_state(rt->refl)){
                    const UINT channels[]={0,1,4}; ff.reflectionReady=true;
                    for(size_t i=0;i<std::size(channels);++i){ComPtr<ID3D11ShaderResourceView> input;ctx->PSGetShaderResources(layouts[index].slots[channels[i]],1,&input);
                        D3D11_SHADER_RESOURCE_VIEW_DESC v{};if(input)input->GetDesc(&v);
                        if(v.ViewDimension!=D3D11_SRV_DIMENSION_TEXTURE2D || v.Texture2D.MostDetailedMip || !SourceInputs::copy(ctx,input.Get(),v.Format,s->reflMaterial[i],w,h)){ff.reflectionReady=false;break;}}
                    if(ff.reflectionReady)ff.reflectionReady=s->reflCamera.copyCamera(ctx,sig.camera,sig.view,sig.inverse);
                }
                if(s->joinedGeometry && rt->owns && rt->characterTech.handle && r->get_effects_state() && r->get_technique_state(rt->aoTech)){
                    s->materialDiffuse=xiv::psSurface(ctx,sig.diffuse);s->materialSpecular=xiv::psSurface(ctx,sig.specular);
                    // Finish this exact background draw now, before any later material or VFX.
                    // The same stock dispatch produces both shaded background and the R8
                    // filtered image. Do not gate either output on XIV's native AO texture.
                    s->opaque=std::move(target);guard.unlock();replay(ctx);afterOpaque(cmd);guard.lock();
                    if(s->aoRoute==3){resource_view filtered{};r->get_texture_binding(rt->filteredAO,&filtered,nullptr);
                        auto v=reinterpret_cast<ID3D11ShaderResourceView *>(filtered.handle);
                        ComPtr<ID3D11Texture2D> tex;D3D11_TEXTURE2D_DESC desc{};
                        if(v && xiv::srv(v).format==DXGI_FORMAT_R8_UNORM && SourceInputs::desc(v,w,h,tex,desc)){
                            s->materialReady=rt->actorTech.handle!=0;}}
                    if(seedFamily && !SourceInputs::copyScene(ctx,ff.target.Get(),s->familyTarget.world,w,h)){ff.target.Reset();rt->familyResult=5;}
                    return true;
                }
                if(seedFamily){guard.unlock();replay(ctx);guard.lock();if(!SourceInputs::copyScene(ctx,ff.target.Get(),s->familyTarget.world,w,h)){ff.target.Reset();rt->familyResult=5;}return true;}
                // No character join: never feed a world-only depth to the geometry
                // chain. Consume only the pinned world draw and arm stock AO at
                // exactly its original downstream boundary (including actor draws).
                if(!s->joinedGeometry && !ff.attempted && !s->route.familyRan && rt->owns && rt->mist.handle &&
                   std::find(rt->plan.early.begin(),rt->plan.early.end(),rt->mist.handle)!=rt->plan.early.end() && r->get_effects_state() && r->get_technique_state(rt->mist)){
                    auto l=tagged && index<std::size(layouts)?CompositeCapture::layoutFor(layouts[index]):nullptr;
                    const char *why=nullptr;
                    if(!l || l->normal!=sig.normal || l->camera!=sig.camera || l->viewOffset!=sig.view || l->invProjOffset!=sig.inverse)why="unreviewed composite/layout";
                    else if(s->route.secondary || tr.vpCount!=1 || vp.MinDepth!=0 || vp.MaxDepth!=1)why="unsupported command stream/viewport";
                    else {
                        // No projection or replay outside the bridge's weather/time gate.
                        guard.unlock();inPreUI=r;rt->lw.publish(r,cmd);inPreUI=nullptr;guard.lock();
                        if(!rt->lw.mistAllowed)why="environment gate closed";
                        else if((why=s->mistCamera.copyMistWorld(ctx,*l,w,h,s->mistWorld))==nullptr){
                            if(!s->familyTarget.prepareMistWorld(ctx,target.Get(),w,h))why="private target unavailable";
                            else if(!SourceInputs::copyScene(ctx,target.Get(),s->familyTarget.before,w,h))why="pre-world color snapshot unavailable";
                        }
                    }
                    if(!why){
                        inspectRaw(s,ctx,index);ff.attempted=true;s->route.familyRan=true;
                        const bool armAO=s->aoWanted;auto &ft=s->familyTarget;guard.unlock();replay(ctx); // suppress original below even on a private failure
                        inPreUI=r;
                        preserveCBWindows(ctx,[&]{
                            if(!SourceInputs::copyScene(ctx,target.Get(),ft.current,w,h))return;
                            ctx->CopyResource(ft.image.Get(),ft.current.texture.Get());
                            consume(r,rt,cmd);familyCall=true;privateDepth={(uint64_t)s->mistWorld.depth()};
                            // PRE==NOW: no intervening actor or effect has been drawn.
                            bool drawn=drawMist(r,rt,cmd,s,s->mistCamera.cameraRows(),ft.current.view.Get());
                            privateDepth={};dispatchProbe={};expectedFamily=0;familyCall=false;
                            if(!drawn)return;
                            if(!ft.blit(ctx,target.Get(),ft.mistValid.Get(),ft.read.Get(),s->mistWorld.depth(),ft.before.view.Get(),ft.current.view.Get(),true))return;
                            s->mistThisFrame=true;
                        });
                        inPreUI=nullptr;guard.lock();rt->lastMist=s->mistThisFrame?GetTickCount64():0;
                        if(s->mistThisFrame)rt->familyResult=6;
                        if(armAO)s->opaque=std::move(target);tr.reason="armed on opaque geometry only";return true;
                    }
                }
                if(s->aoWanted)s->opaque=std::move(target);tr.reason="armed on opaque geometry only";}
        }
    }
    if(!tagged && !uiMatch)return false;
    if(tagged && stageTrace && s->tracedFrames<16) {
        if(index>=std::size(layouts) && index<uiBase) s->sawLighting=true;
        if(s->sawLighting && index>=uiBase) s->sawLater=true;
        if(index>=stageBase+std::size(stageMarkers)) return false;
        UINT family=index>=stageBase ? stageMarkers[index-stageBase].family : index>=uiBase ? 5 : index>=std::size(layouts) ? 6 : 7;
        // Only log after lighting to avoid title-screen traffic. Bounded to avoid logging every draw.
        if(s->sawLighting && s->transitions<64) {
            ComPtr<ID3D11RenderTargetView> target;ctx->OMGetRenderTargets(1,&target,nullptr);ComPtr<ID3D11Resource> image;if(target)target->GetResource(&image);
            uintptr_t id=reinterpret_cast<uintptr_t>(image.Get());
            if(family!=s->previousFamily || id!=s->previousTarget) {
                static const char *labels[]={"?","vfx-candidate","fog-candidate","water-candidate","caustics-candidate","ui","lighting","scene-composite"};
                s->previousFamily=family;s->previousTarget=id;
                if(s->tracedFrames || s->sawLater) {char msg[180];snprintf(msg,sizeof msg,"Mugi route trace frame=%u transition=%u family=%s target=%p backbuffer=%d",s->tracedFrames,++s->transitions,labels[family],image.Get(),id==s->runtime->get_current_back_buffer().handle);log::message(log::level::info,msg);}
            }
        }
    }
    if(index>=stageBase) return false; // observing a candidate is never permission to render there
    if(uiMatch) {
        s->familyFrame.target.Reset();s->opaque.Reset(); // HUD is never an AO target or catch-up point.
        auto r=s->runtime;
        if(!r || !s->route.observeHUD())return false;
        auto rt=state<Runtime>(r);if(!rt || !rt->owns)return false;
        s->uiCRC=uiCRC;
        ComPtr<ID3D11RenderTargetView> target;ctx->OMGetRenderTargets(1,&target,nullptr);
        ComPtr<ID3D11Resource> image;if(target)target->GetResource(&image);
        if(!image || reinterpret_cast<uint64_t>(image.Get())!=r->get_current_back_buffer().handle){s->uiState=1;return false;}
        D3D11_RENDER_TARGET_VIEW_DESC v;target->GetDesc(&v);
        if(v.ViewDimension!=D3D11_RTV_DIMENSION_TEXTURE2D || v.Texture2D.MipSlice || (v.Format!=DXGI_FORMAT_R8G8B8A8_UNORM && v.Format!=DXGI_FORMAT_B8G8R8A8_UNORM)){s->uiState=2;return false;}
        if(rt->hudResource!=reinterpret_cast<uint64_t>(image.Get()) || !rt->hudSRGB){ComPtr<ID3D11Device> dev;ctx->GetDevice(&dev);
            if(!lateViews(dev.Get(),image.Get(),v.Format,target,rt->hudSRGB)){s->uiState=2;return false;}rt->hudResource=reinterpret_cast<uint64_t>(image.Get());}
        if(!s->route.claimVisibleHUD())return false;
        auto srgb=rt->hudSRGB;s->uiState=3;guard.unlock();drawLate(r,rt,cmd,target.Get(),srgb.Get());
        return false; // let the original HUD draw follow the effect
    }
    if(index>=std::size(layouts)){
        if(s->aoWanted && s->route.canArm() && !s->ao.camera && index<uiBase){UINT w,h;s->runtime->get_screenshot_width_and_height(&w,&h);
            const auto &l=lighting[index-std::size(layouts)];s->ao.lightCamera(ctx,l,w,h);}
        return false;
    }
    inspectRaw(s,ctx,index);return false;
}
static void inspectRaw(Device *s,ID3D11DeviceContext *ctx,UINT index){
    if(!s->wanted || s->status>=2) return;
    std::array<ComPtr<ID3D11ShaderResourceView>,5> views;
    for(int i=0;i<5;++i) ctx->PSGetShaderResources(layouts[index].slots[i],1,&views[i]);
    if(s->status==1) {
        for(int i=0;i<5;++i) if(views[i].Get()!=s->seen[i].Get()) s->status=3;
        return; // first draw of the unique set, not the last contents before present
    }
    s->status=2; // partial output is never published
    ComPtr<ID3D11Device> dev; ctx->GetDevice(&dev);
    std::array<ComPtr<ID3D11Texture2D>,5> src;
    for(int i=0;i<5;++i) {
        s->failedSlot=layouts[index].slots[i]; s->failedFormat=DXGI_FORMAT_UNKNOWN; s->why="null SRV";
        if(!views[i]) return;
        D3D11_SHADER_RESOURCE_VIEW_DESC v; views[i]->GetDesc(&v);
        s->failedFormat=v.Format; s->why="unsupported view or texture layout";
        if(v.ViewDimension!=D3D11_SRV_DIMENSION_TEXTURE2D || v.Texture2D.MostDetailedMip || !supported(v.Format)) return;
        ComPtr<ID3D11Resource> res; views[i]->GetResource(&res);
        if(FAILED(res.As(&src[i]))) return;
        D3D11_TEXTURE2D_DESC d; src[i]->GetDesc(&d);
        if(d.MipLevels!=1 || d.ArraySize!=1 || d.SampleDesc.Count!=1) return;
        auto &c=s->copies[i];
        if(i && (d.Width!=s->copies[0].width || d.Height!=s->copies[0].height)) { s->why="input dimensions differ"; return; }
        if(c.view && c.width==d.Width && c.height==d.Height && c.format==v.Format) continue;
        Snapshot fresh; fresh.width=d.Width; fresh.height=d.Height; fresh.format=v.Format;
        d.Format=v.Format; d.Usage=D3D11_USAGE_DEFAULT; d.BindFlags=D3D11_BIND_SHADER_RESOURCE; d.CPUAccessFlags=d.MiscFlags=0;
        s->why="snapshot allocation or SRV creation failed";
        if(FAILED(dev->CreateTexture2D(&d,nullptr,&fresh.texture)) || FAILED(dev->CreateShaderResourceView(fresh.texture.Get(),nullptr,&fresh.view))) return;
        c=std::move(fresh);
    }
    for(int i=0;i<5;++i) ctx->CopyResource(s->copies[i].texture.Get(),src[i].Get());
    s->seen=std::move(views); s->status=1; return; // never suppress game draw
}
// Preserve the water-only snapshot before the first subsequent RT change or clear (after the game draw).
static void flushMasks(command_list *cmd){
    if(inPreUI)return; auto s=state<Device>(cmd->get_device());if(!s)return;
    std::lock_guard guard(s->lock);if(cmd!=s->immediate || !s->ao.pendingMasks() || !s->runtime)return;
    UINT w,h;s->runtime->get_screenshot_width_and_height(&w,&h);s->ao.flushMasks(reinterpret_cast<ID3D11DeviceContext *>(cmd->get_native()),w,h);
}
static void rtChange(command_list *cmd,uint32_t,const resource_view *,resource_view){flushMasks(cmd);}
static bool rtClear(command_list *cmd,resource_view v,const float[4],uint32_t,const rect *){if(!inPreUI)writeBoundary(cmd,cmd->get_device()->get_resource_from_view(v));return false;}
static bool draw(command_list *c,uint32_t n,uint32_t count,uint32_t first,uint32_t base){
    return capture(c,[=](ID3D11DeviceContext *ctx){if(!n && !count)ctx->DrawAuto();else ctx->DrawInstanced(n,count,first,base);});}
static bool indexed(command_list *c,uint32_t n,uint32_t count,uint32_t first,int32_t vertex,uint32_t base){
    return capture(c,[=](ID3D11DeviceContext *ctx){ctx->DrawIndexedInstanced(n,count,first,vertex,base);});}
static bool indirect(command_list *c,indirect_command op,resource args,uint64_t offset,uint32_t n,uint32_t){
    if(op==indirect_command::dispatch){computeBoundary(c);auto s=state<Device>(c->get_device());if(s){std::lock_guard lock(s->lock);if(c==s->immediate){s->links={};s->activeAO={};}}return false;}
    if(n!=1 || offset>UINT_MAX || (op!=indirect_command::draw && op!=indirect_command::draw_indexed)){finishActors(c);finishFamily(c);if(auto s=state<Device>(c->get_device())){std::lock_guard guard(s->lock);if(c==s->immediate){s->familyFrame.preUIMist=false;}}return false;}
    return capture(c,[=](ID3D11DeviceContext *ctx){auto buf=reinterpret_cast<ID3D11Buffer *>(args.handle);if(op==indirect_command::draw)ctx->DrawInstancedIndirect(buf,UINT(offset));else ctx->DrawIndexedInstancedIndirect(buf,UINT(offset));});}
static void begin(effect_runtime *r,command_list *cmd,resource_view,resource_view) {
    auto rt=state<Runtime>(r); if(!rt) return;
    auto s=state<Device>(r->get_device()); std::lock_guard guard(s->lock);
    s->aoWanted=rt->aoTech.handle && r->get_technique_state(rt->aoTech) && !rt->aoUniforms.empty();
    s->wanted=rt->wantsRaw(r);
    rt->lw.publish(r,cmd);
    UINT w,h; r->get_screenshot_width_and_height(&w,&h);
    int publishedStatus=0;
    if(inPreUI==r && familyCall && expectedFamily && !depthBound){previousDepth={};previousGamma={};r->get_texture_binding(dispatchProbe,&previousDepth,&previousGamma);
        if(privateDepth.handle){r->update_texture_bindings("DEPTH",privateDepth,privateDepth);depthBound=true;}}
    if(inPreUI==r && !familyCall && !stackCall && s->aoMask){
        if(stageTrace && rt->controlLines<48 && rt->controls[0].handle && rt->controls[1].handle && rt->controls[2].handle){
            float v[3];for(unsigned i=0;i<3;++i)r->get_uniform_value_float(rt->controls[i],v+i,1);
            if(memcmp(v,rt->lastControls,sizeof v)){char line[180];snprintf(line,sizeof line,"XeGTAO dispatch controls: radius=%.5g multiplier=%.5g final power=%.5g",v[0],v[1],v[2]);log::message(log::level::info,line);memcpy(rt->lastControls,v,sizeof v);++rt->controlLines;}}

        bool privateDepth=s->nativeCall || (s->joinedGeometry && rt->characterTech.handle);resource_view depth{};if(!privateDepth)r->get_texture_binding(rt->stockDepth,&depth,nullptr);
        auto raw=s->nativeCall && !s->joinedGeometry?s->nativeDepth.Get():s->pendingDepth.Get();if(privateDepth?!raw:!depth.handle)s->aoRoute=2;
        else publishedStatus=int(s->aoMask);
        ID3D11ShaderResourceView *views[]={s->ao.color[0].view.Get(),(s->aoMask&2)?s->ao.color[1].view.Get():nullptr,(s->aoMask&4)?s->ao.color[2].view.Get():nullptr,s->ao.matrices.cameraRows(),privateDepth?raw:nullptr,s->applyingActors?s->beforeActors.view.Get():nullptr};
        for(int i=0;i<std::size(aoNames);++i)if(views[i]!=rt->aoPublished[i].Get()){r->update_texture_bindings(aoNames[i],{reinterpret_cast<uint64_t>(views[i])},{});rt->aoPublished[i]=views[i];}
    }
    for(auto u:rt->aoUniforms) r->set_uniform_value_int(u,&publishedStatus,1);
    const int status=s->runtimes==1 && cmd==s->immediate ? s->status : 3;
    for(int i=0;i<5;++i) {
        auto view=status==1 ? s->copies[i].view.Get() : nullptr;
        if(view==rt->published[i].Get()) continue;
        r->update_texture_bindings(names[i],{reinterpret_cast<uint64_t>(view)},{}); rt->published[i]=view;
    }
    for(auto u:rt->uniforms) r->set_uniform_value_int(u,&status,1);
    if(rt->last!=status && !rt->uniforms.empty()) {
        char text[180]; snprintf(text,sizeof(text),"Mugi capture status %d; buffer0 %ux%u; DXGI view formats %u/%u/%u/%u/%u (last allocations)",status,s->copies[0].width,s->copies[0].height,(UINT)s->copies[0].format,(UINT)s->copies[1].format,(UINT)s->copies[2].format,(UINT)s->copies[3].format,(UINT)s->copies[4].format);
        if(status==2) snprintf(text,sizeof(text),"Mugi capture status 2 at PS t%d (DXGI format %u): %s",s->failedSlot,(UINT)s->failedFormat,s->why);
        log::message(log::level::info,text); rt->last=status;
    }
}
static void rendered(effect_runtime *r,effect_technique t,command_list *,resource_view,resource_view) {
    if(inPreUI!=r)return;
    if(familyCall){if(t.handle==expectedFamily && depthBound){resource_view actual{};r->get_texture_binding(dispatchProbe,&actual,nullptr);familyRendered=actual.handle==privateDepth.handle;}return;}
    auto rt=state<Runtime>(r); if(!rt)return;
    auto s=state<Device>(r->get_device()); std::lock_guard guard(s->lock); if(stackCall || s->aoRoute==2)return;
    if(s->applyingActors && rt->actorTech.handle==t.handle){s->joinedColor=true;s->aoRoute=5;}
    else if(s->nativeCall && rt->nativeTech.handle==t.handle){s->nativeDone=true;s->aoRoute=4;}
    else if(rt->preUI.handle==t.handle || rt->characterTech.handle==t.handle)s->aoRoute=3;
}
static void finishStack(effect_runtime *r,command_list *,resource_view,resource_view){
    if(inPreUI==r && familyCall)restoreFamilyDepth(r);
    if(inPreUI!=r || !stackCall)return;auto s=state<Device>(r->get_device());std::lock_guard lock(s->lock);s->uiState=s->route.noHUD?6:4;
}
// Lightwarden distinguishes no UI from an unsupported first UI target. Only
// the former may finish ordinary post at present. Never finish AO here.
// Only our same-process sender sets Mirror+16 to the PID when Dalamud reports UI hidden.
// Sample at presentation, independently of which effects subscribed to atmosphere inputs.
static bool confirmedHidden(Runtime *rt){
    using namespace lw_bridge;const auto now=GetTickCount64();auto page=rt->lw.mugi[Atmos].open(Atmos,now,true);
    if(!page.words)return false;Progress unused{};bool hidden=false;
    return sample(page,Mirror,now,unused,[&]{return page.u(3136);},[&]{hidden=page.u(3152)==GetCurrentProcessId() && now-page.tick(3144)<=100;}) && hidden;
}
static void beforePresent(command_queue *q,swapchain *chain,const rect *,const rect *,uint32_t,const rect *){
    auto s=state<Device>(q->get_device());if(!s || !chain)return;
    std::unique_lock lock(s->lock);auto r=s->runtime;
    if(!r || r->get_native()!=chain->get_native() || !state<Runtime>(r)->owns)return;
    auto rt=state<Runtime>(r);auto c=q->get_immediate_command_list();s->familyFrame.target.Reset();s->actorBatch.Reset();s->opaque.Reset();
    if(s->route.secondary && !s->route.hudSeen)s->uiState=7;
    if(s->runtimes==1 && c==s->immediate && s->route.claimNoHUD(s->route.secondary && !s->route.hudSeen && !s->route.noHUD && confirmedHidden(rt))){
        auto image=reinterpret_cast<ID3D11Resource *>(r->get_current_back_buffer().handle);ComPtr<ID3D11Texture2D> tex;
        if(image && SUCCEEDED(image->QueryInterface(IID_PPV_ARGS(&tex)))){D3D11_TEXTURE2D_DESC d;tex->GetDesc(&d);UINT w,h;r->get_screenshot_width_and_height(&w,&h);
            ComPtr<ID3D11Device> dev;tex->GetDevice(&dev);ComPtr<ID3D11RenderTargetView> target,srgb;
            if(d.Width==w && d.Height==h && d.ArraySize==1 && d.SampleDesc.Count==1 && lateViews(dev.Get(),image,d.Format,target,srgb)){
                s->uiState=5;lock.unlock();drawLate(r,rt,c,target.Get(),srgb.Get());return;}}
        s->uiState=2;}
    lock.unlock();r->render_effects(c,{},{});
}
static void end_frame(effect_runtime *r) {
    if(auto s=state<Device>(r->get_device())) {
        std::lock_guard guard(s->lock); auto rt=state<Runtime>(r);
        if(rt)rt->lw.pending=true;
        if(rt && rt->owns){
            if(stageTrace && s->familyWanted && rt->lastFamily!=rt->familyResult){const char *lines[]={"family route: missing joined composite/depth or lighting inputs; geometry effects skipped","family route: permutation pending or chain incomplete; RGB not committed","family route: complete opaque RGB chain committed before next draw","family route: world captured; no matching opaque actors before HUD/present","family route: actor batch open; no safe closing draw","family route: scene snapshot or private render target failed","family route: world-only mist committed; character join missing","family route: joined mist RGB committed before next draw","family route: joined inputs captured; no enabled/ready output","family route: ground mist blended before preset color processing and HUD","family route: ground mist blended on no-HUD scene"};log::message(log::level::info,lines[rt->familyResult]);}
            rt->lastFamily=s->familyWanted?rt->familyResult:-1;planFamily(r,rt);s->familyWanted=!rt->plan.early.empty();
            if(stageTrace && rt->lastEarly!=rt->plan.early){for(auto id:rt->plan.early){char file[260]{},tech[192]{},line[520];r->get_technique_effect_name({id},file);r->get_technique_name({id},tech);snprintf(line,sizeof line,"Mugi family: opaque %s@%s",tech,file);log::message(log::level::info,line);}rt->lastEarly=rt->plan.early;}
            if(rt->lastSkipped!=rt->plan.skipped){for(auto id:rt->plan.skipped){char file[260]{},tech[192]{},line[560];r->get_technique_effect_name({id},file);r->get_technique_name({id},tech);snprintf(line,sizeof line,"Mugi strict AO split: skipped %s@%s (unsupported phase, dependency or engine-only behavior); no late draw",tech,file);log::message(log::level::info,line);}rt->lastSkipped=rt->plan.skipped;}
            unsigned joined=unsigned(s->joinedGeometry)+2*unsigned(s->joinedColor);if(stageTrace && s->aoWanted && joined!=rt->lastMat && rt->matLines<48){char line[140];snprintf(line,sizeof line,"Opaque XeGTAO: character G-buffer normal/depth linked=%d, opaque character color linked=%d",int(s->joinedGeometry),int(s->joinedColor));log::message(log::level::info,line);rt->lastMat=joined;++rt->matLines;}
            if(stageTrace && rt->lastUI!=s->uiState){static const char *const names[]={"no HUD boundary: skipped","first UI target offscreen: skipped","unsupported HUD view: skipped","preset not dispatched","preset finished before HUD","no HUD: late dispatch requested","no HUD: late effects finished at frame end","uninspected secondary commands: no end-of-frame fallback"};
                char text[150];snprintf(text,sizeof text,"Mugi routing: %s (HUD PS %08x)",names[s->uiState],s->uiCRC);log::message(log::level::info,text);rt->lastUI=s->uiState;}
            if(stageTrace && s->aoWanted && s->aoRoute==0 && rt->traceLines<32){auto &tr=s->opaqueTrace;char line[360];snprintf(line,sizeof line,"Mugi AO miss: %s; composites=%u postHUD=%u HUD=%08x RT0=%ux%u mips=%u samples=%u DXGI=%u view=%u viewports=%u origin=(%.7g,%.7g) size=%.9gx%.9g output=%ux%u",tr.reason,tr.draws,tr.afterHUD,s->uiCRC,tr.rtW,tr.rtH,tr.mips,tr.samples,tr.format,tr.view,tr.vpCount,tr.vpX,tr.vpY,tr.vpW,tr.vpH,tr.expectedW,tr.expectedH);if(strcmp(line,rt->lastTrace)){snprintf(rt->lastTrace,sizeof rt->lastTrace,"%s",line);++rt->traceLines;log::message(log::level::info,line);}}
            if(stageTrace && s->aoWanted && rt->lastAO!=s->aoRoute){static const char *const names[]={"no supported opaque boundary","inputs unavailable or effect permutation pending","DEPTH unavailable","base+decal passes finished on opaque composite","native lighting: private red visibility produced at linked AO consumer","Stock XeGTAO RGB/Debug applied to completed opaque character color"};log::message(log::level::info,names[s->aoRoute]);rt->lastAO=s->aoRoute;}
            s->aoWanted=rt->aoTech.handle && r->get_technique_state(rt->aoTech) && !rt->aoUniforms.empty();
        }
        bool validSpell=rt && rt->owns && s->runtimes==1 && s->mistThisFrame;
        if(rt && rt->lw.spellWanted && s->immediate){auto ctx=reinterpret_cast<ID3D11DeviceContext*>(s->immediate->get_native());auto &fx=s->fragments;
            fx.finish(ctx,validSpell?rt->lw.spellKey:SpellCapture::Key{},rt->lw.spellFilter,rt->lw.spellPlayer,rt->lw.actionCount,rt->lw.actionEnds);}
        if(stageTrace && rt && rt->owns && rt->mist.handle && r->get_technique_state(rt->mist)){
            auto &a=s->spellStats;++a.frames;a.mist+=s->mistThisFrame;a.secondary+=s->route.secondary;a.bridge+=rt->lw.spellKey.zone!=0;a.actions+=rt->lw.actionCount!=0;
            a.finished+=validSpell && s->fragments.binding(rt->lw.spellKey)!=nullptr;
            const auto now=GetTickCount64();if(now>=s->nextSpellReport){char line[480];snprintf(line,sizeof line,"Ability wake: frames=%u mist=%u secondary=%u requested=%d bridge=%u actionFrames=%u | matchedPS=%u sceneEligible=%u matchedVS=%u targetOK=%u capturedDraws=%u reducedFrames=%u boundFrames=%u lastCaptureReject=%s",a.frames,a.mist,a.secondary,rt->lw.spellWanted,a.bridge,a.actions,a.ps,a.scene,a.vs,a.target,a.kept,a.finished,a.bound,s->fragments.rejectReason);log::message(log::level::info,line);s->nextSpellReport=now+5000;a={};s->fragments.rejectReason="none";}
        }
        float sunStrength=0;s->sunWanted=rt && rt->owns && rt->sunCount.handle && rt->sunStrength.handle && rt->mist.handle && r->get_technique_state(rt->mist) && r->get_effects_state();if(s->sunWanted){r->get_uniform_value_float(rt->sunStrength,&sunStrength,1);s->sunWanted=sunStrength>0;}
        if(s->sunWanted && s->mistThisFrame && s->lastSun!=int(s->sun.count) && GetTickCount64()>=s->nextSun){char txt[160];snprintf(txt,sizeof txt,"Ground mist sun: %u directional draws, %u atlas records this frame",s->sun.observed,s->sun.count);log::message(log::level::info,txt);s->lastSun=int(s->sun.count);s->nextSun=GetTickCount64()+5000;}
        s->waterTrace.finish();
        if(stageTrace && s->sawLighting && s->sawLater && s->tracedFrames<16) ++s->tracedFrames;
        s->reset();
    }
}

// Prepare only private state in the inactive bank. No rendering, publication or
// alteration of the current generation. Failed preparation unwinds in this DLL.
static bool prepare(effect_runtime *r) noexcept {
    try { device_init(r->get_device()); runtime_init(r); reload(r); return true; }
    catch (...) { runtime_destroy(r); device_destroy(r->get_device()); return false; }
}
extern "C" __declspec(dllexport) bool MugiOpenV1(const char *contract, unsigned slot,
    HMODULE resident, HMODULE host, MugiModule *out) {
    if (strcmp(contract,MUGI_CONTRACT) || slot>1) return false;
    bank=slot; internal::get_current_module_handle(resident); internal::get_reshade_module_handle(host);
    readTraceOption();
    *out={MUGI_BUILD,prepare,device_init,device_destroy,runtime_init,runtime_destroy,
#define EVENT(e,fn) fn,
#include "module_events.inc"
#undef EVENT
    }; return true;
}
