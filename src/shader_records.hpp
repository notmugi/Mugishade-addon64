#pragma once
#include <d3d11.h>
#include <algorithm>
#include <array>
#include <iterator>
struct Mapping { uint32_t crc; UINT slots[5]; size_t size; uint8_t digest[16]; };
static constexpr Mapping layouts[] = {
#include "mapping.inc"
};
struct LightingLayout { uint32_t crc; size_t size; uint8_t digest[16]; UINT normal, depth, camera, viewOffset, invProjOffset; };
static constexpr LightingLayout lighting[] = {
#include "lighting.inc"
};
struct UIShader {uint32_t crc; size_t size; uint8_t digest[16];};
static constexpr UIShader uiShaders[]={
#include "ui.inc"
};
static constexpr UINT uiBase=UINT(std::size(layouts)+std::size(lighting));
// Developer-only trace: observe the first 16 frames with candidate draws after lighting.
// Disabled by default: never tag or inspect extra draw families in normal gameplay.
static bool stageTrace=false;
struct StageMarker {size_t size; uint8_t digest[16]; uint32_t crc; UINT family;};
static constexpr StageMarker stageMarkers[]={
#include "stage_trace.inc"
};
static constexpr UINT stageBase=uiBase+UINT(std::size(uiShaders));
#include "xiv_semantics.hpp"
#include "ui_semantics.hpp"
struct __declspec(uuid("1364ba2b-a9c2-4d05-a287-7ab13079fbb5")) GroupTag {};
struct Group {uint32_t crc; UINT bits;}; static constexpr Group groups[]={
#include "ao_groups.inc"
};
struct __declspec(uuid("09923820-18fd-4439-84b4-06318761bed0")) OpaqueTag {};
static constexpr StageMarker characterPasses[]={
#include "opaque_passes.inc"
};
struct __declspec(uuid("edf62a1a-05c4-4cdb-a908-9a47ce16b2cd")) ShaderTag {};
static constexpr auto crc_table() {
    std::array<uint32_t, 256> t{};
    for (uint32_t i=0;i<256;++i) { uint32_t c=i; for(int j=0;j<8;++j) c=(c>>1)^((0u-(c&1))&0xedb88320u); t[i]=c; }
    return t;
}
static void pipeline_init(device *d, pipeline_layout, uint32_t count, const pipeline_subobject *sub, pipeline p) {
    if (d->get_api()!=device_api::d3d11 || count!=1 || (sub->type!=pipeline_subobject_type::pixel_shader && sub->type!=pipeline_subobject_type::compute_shader && sub->type!=pipeline_subobject_type::vertex_shader) || !p.handle) return;
    const auto &s=*static_cast<const shader_desc *>(sub->data);
    if (!s.code || s.code_size<32 || memcmp(s.code,"DXBC",4)) return;
    bool vs=sub->type==pipeline_subobject_type::vertex_shader,cs=sub->type==pipeline_subobject_type::compute_shader;
    bool ui=!cs && xiv::primitiveUI(s.code,s.code_size,vs);if(vs){if(ui){UINT yes=1;reinterpret_cast<ID3D11DeviceChild *>(p.handle)->SetPrivateData(__uuidof(xiv::UiStage),sizeof yes,&yes);}return;}
    auto sig=xiv::identify(s.code,s.code_size,cs);
    if(sig.role!=xiv::unknown)reinterpret_cast<ID3D11DeviceChild *>(p.handle)->SetPrivateData(__uuidof(xiv::Signature),sizeof(sig),&sig);
    if(cs)return;
    static constexpr auto table=crc_table(); uint32_t c=~0u;
    auto bytes=static_cast<const uint8_t *>(s.code);
    for(size_t j=0;j<s.code_size;++j)c=(c>>8)^table[(c^bytes[j])&255];
    const uint32_t sum=~c;if(ui)reinterpret_cast<ID3D11DeviceChild *>(p.handle)->SetPrivateData(__uuidof(xiv::UiStage),sizeof sum,&sum);auto g=std::lower_bound(std::begin(groups),std::end(groups),sum,[](Group x,uint32_t y){return x.crc<y;});
    if(g!=std::end(groups) && g->crc==sum) reinterpret_cast<ID3D11PixelShader *>(p.handle)->SetPrivateData(__uuidof(GroupTag),sizeof(UINT),&g->bits);
    auto pass=std::lower_bound(std::begin(characterPasses),std::end(characterPasses),s.code_size,[](const StageMarker &m,size_t n){return m.size<n;});
    for(;pass!=std::end(characterPasses) && pass->size==s.code_size;++pass)if(pass->crc==sum && !memcmp(pass->digest,bytes+4,16)){
        reinterpret_cast<ID3D11PixelShader *>(p.handle)->SetPrivateData(__uuidof(OpaqueTag),sizeof(UINT),&pass->family);break;}
    auto tag=[&](const auto &entries, UINT base) { for(UINT i=0;i<std::size(entries);++i) {
        if(s.code_size!=entries[i].size || memcmp(bytes+4,entries[i].digest,16)) continue;
        c=~0u;
        for(size_t j=0;j<s.code_size;++j) c=(c>>8)^table[(c^bytes[j])&255];
        if(entries[i].crc!=~c) continue;
        // COM owns the marker, including its lifetime across handle reuse.
        UINT id=base+i; reinterpret_cast<ID3D11PixelShader *>(p.handle)->SetPrivateData(__uuidof(ShaderTag),sizeof(id),&id); return;
    }}; tag(layouts,0); tag(uiShaders,uiBase);
    auto it=std::lower_bound(std::begin(lighting),std::end(lighting),s.code_size,[](const auto &l,size_t n){return l.size<n;});
    for(;it!=std::end(lighting) && it->size==s.code_size;++it) if(!memcmp(bytes+4,it->digest,16)) {
        c=~0u; for(size_t j=0;j<s.code_size;++j) c=(c>>8)^table[(c^bytes[j])&255];
        if(~c==it->crc) {UINT id=UINT(std::size(layouts)+(it-lighting)); reinterpret_cast<ID3D11PixelShader *>(p.handle)->SetPrivateData(__uuidof(ShaderTag),sizeof(id),&id);return;}
    }
    if(stageTrace) {
        auto it=std::lower_bound(std::begin(stageMarkers),std::end(stageMarkers),s.code_size,[](const StageMarker &m,size_t n){return m.size<n;});
        for(;it!=std::end(stageMarkers) && it->size==s.code_size;++it) if(!memcmp(it->digest,bytes+4,16)) {
            uint32_t sum=~0u; for(size_t j=0;j<s.code_size;++j) sum=(sum>>8)^table[(sum^bytes[j])&255];
            if(~sum==it->crc) {UINT id=stageBase+UINT(it-stageMarkers);reinterpret_cast<ID3D11PixelShader *>(p.handle)->SetPrivateData(__uuidof(ShaderTag),sizeof(id),&id);break;}
        }
    }
}
static void readTraceOption() {
    char opt[2]={}; stageTrace=GetEnvironmentVariableA("MUGI_XIV_TRACE_STAGES",opt,sizeof opt)==1 && opt[0]=='1';
}
