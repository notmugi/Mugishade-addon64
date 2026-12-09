// bash tests/world_mist.sh transparency -- actual D3D11 state and shader commits with synthetic layer snapshots.
#include <d3d11_1.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <limits>
struct LightingLayout {uint32_t crc;size_t size;uint8_t digest[16];UINT normal,depth,camera,viewOffset,invProjOffset;};
#include "lighting_capture.hpp"
using Microsoft::WRL::ComPtr;
struct Snapshot {ComPtr<ID3D11Texture2D> texture;ComPtr<ID3D11ShaderResourceView> view;UINT width=0,height=0;DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;};
static bool supported(DXGI_FORMAT f){return f==DXGI_FORMAT_R32G32B32A32_FLOAT;}
#include "source_inputs.hpp"
#include "ao_target.hpp"
#include "family_target.hpp"
#define CHECK(x) do {if(!(x)){std::fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
int main(){
    ComPtr<ID3D11Device>d;ComPtr<ID3D11DeviceContext>c;CHECK(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&c)));
    using R=TransparencyRun;R run;CHECK(R::classify(c.Get())==R::unknown);
    D3D11_BLEND_DESC b{};auto &a=b.RenderTarget[0];a.BlendEnable=1;a.RenderTargetWriteMask=15;a.SrcBlend=D3D11_BLEND_SRC_ALPHA;a.DestBlend=D3D11_BLEND_INV_SRC_ALPHA;a.BlendOp=a.BlendOpAlpha=D3D11_BLEND_OP_ADD;a.SrcBlendAlpha=D3D11_BLEND_ONE;a.DestBlendAlpha=D3D11_BLEND_INV_SRC_ALPHA;
    auto bind=[&]{ComPtr<ID3D11BlendState>state;CHECK(SUCCEEDED(d->CreateBlendState(&b,&state)));c->OMSetBlendState(state.Get(),nullptr,~0u);return R::classify(c.Get());};
    CHECK(bind()==R::over);a.RenderTargetWriteMask=7;CHECK(bind()==R::unknown);a.DestBlend=D3D11_BLEND_ONE;CHECK(bind()==R::additive);run.note(R::additive);run.note(R::over);CHECK(run.kind==R::unknown);c->OMSetBlendState(nullptr,nullptr,~0u);
    constexpr UINT W=6;struct P {float r,g,b,a;};P world[W],pre[W],cur[W],fx[W],fog[W],got[W];
    for(UINT x=0;x<W;++x)world[x]=pre[x]=cur[x]={.25f,.25f,.25f,.25f};
    world[0].r=pre[0].r=cur[0].r=3; // HDR world, AO must not darken; other channels can receive mist
    pre[1]=cur[1]={.625f,.625f,.625f,.625f}; // half cover over .25 world alpha
    pre[2]=cur[2]={1,1,1,1}; // opaque layer
    pre[3]=cur[3]={.5f,.5f,.5f,1};world[3].a=1; // saturated base alpha: no quotient
    cur[4]={.375f,.375f,.375f,.875f}; // matched actor
    for(auto &p:fx)p={.125f,.125f,.125f,1};
    D3D11_TEXTURE2D_DESC td{};td.Width=W;td.Height=td.MipLevels=td.ArraySize=td.SampleDesc.Count=1;td.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;td.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D>scene,staging;ComPtr<ID3D11RenderTargetView>rt;CHECK(SUCCEEDED(d->CreateTexture2D(&td,nullptr,&scene)));CHECK(SUCCEEDED(d->CreateRenderTargetView(scene.Get(),nullptr,&rt)));
    td.BindFlags=0;td.Usage=D3D11_USAGE_STAGING;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;CHECK(SUCCEEDED(d->CreateTexture2D(&td,nullptr,&staging)));
    auto put=[&](ID3D11Texture2D *t,P *p){c->UpdateSubresource(t,0,nullptr,p,sizeof got,0);};auto read=[&](ID3D11Texture2D *t,P *p){c->CopyResource(staging.Get(),t);D3D11_MAPPED_SUBRESOURCE m;CHECK(SUCCEEDED(c->Map(staging.Get(),0,D3D11_MAP_READ,0,&m)));memcpy(p,m.pData,sizeof got);c->Unmap(staging.Get(),0);};
    FamilyTarget ft;put(scene.Get(),world);CHECK(SourceInputs::copyScene(c.Get(),rt.Get(),ft.world,W,1));put(scene.Get(),pre);CHECK(SourceInputs::copyScene(c.Get(),rt.Get(),ft.before,W,1));put(scene.Get(),cur);CHECK(ft.assemble(c.Get(),rt.Get(),W,1));put(ft.image.Get(),fx);CHECK(ft.commit(c.Get(),rt.Get(),true));CHECK(ft.seedMist(c.Get(),rt.Get()));read(ft.image.Get(),fog);
    CHECK(fog[0].r==3 && fog[1].r==.25f && fog[4].r==.125f && fog[5].r==.125f); // realistic private mist inputs
    for(auto &p:fog){p.g+=.25f;p.b+=.25f;p.a=1;}fog[5].r=std::numeric_limits<float>::quiet_NaN();put(ft.image.Get(),fog);
    for(auto mode:{R::over,R::additive,R::unknown}){
        put(ft.image.Get(),fx);put(scene.Get(),cur);CHECK(ft.commit(c.Get(),rt.Get(),true));put(ft.image.Get(),fog);
        CHECK(ft.commitMist(c.Get(),rt.Get(),mode));read(scene.Get(),got);
        for(UINT i=0;i<W;++i)CHECK(got[i].a==cur[i].a);
        CHECK(got[0].r==3 && got[0].g==.5f && got[4].g==.375f && got[5].g==.125f);
        CHECK(got[1].g==cur[1].g+(mode==R::over?.125f:mode==R::additive?.25f:0));
        CHECK(got[2].g==cur[2].g+(mode==R::additive?.25f:0));CHECK(got[3].g==cur[3].g+(mode==R::additive?.25f:0));
    }
    puts("PASS DXVK: HDR AO/mist separation, destination transmission, unknown/saturated alpha, nonfinite output and game alpha");
}
