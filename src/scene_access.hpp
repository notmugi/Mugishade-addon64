#pragma once
#include <d3d11_1.h>
#include <wrl/client.h>
namespace xiv {
// Only consulted while a specific opaque scene image is pending. Compare allocations
// conservatively (including other mips), and release every reference returned by Get*.
template<class V,size_t N> bool usesViews(ID3D11Resource *color,V *(&views)[N]){
    bool hit=false;for(auto v:views)if(v){Microsoft::WRL::ComPtr<ID3D11Resource> r;v->GetResource(&r);hit|=r.Get()==color;v->Release();}return hit;
}
inline bool usesScene(ID3D11DeviceContext *c,ID3D11Resource *color,bool compute){
    if(!color)return true;
    auto reads=[&](auto get){ID3D11ShaderResourceView *v[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT]{};(c->*get)(0,D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT,v);return usesViews(color,v);};
    Microsoft::WRL::ComPtr<ID3D11Device> dev;c->GetDevice(&dev);UINT slots=dev->GetFeatureLevel()>=D3D_FEATURE_LEVEL_11_1?D3D11_1_UAV_SLOT_COUNT:D3D11_PS_CS_UAV_REGISTER_COUNT;
    ID3D11UnorderedAccessView *u[D3D11_1_UAV_SLOT_COUNT]{};
    if(compute){c->CSGetUnorderedAccessViews(0,slots,u);return usesViews(color,u)||reads(&ID3D11DeviceContext::CSGetShaderResources);}
    ID3D11RenderTargetView *rt[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};c->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT,rt,nullptr);if(usesViews(color,rt))return true;
    c->OMGetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,0,slots,u);return usesViews(color,u)||reads(&ID3D11DeviceContext::PSGetShaderResources)||reads(&ID3D11DeviceContext::VSGetShaderResources)||reads(&ID3D11DeviceContext::GSGetShaderResources)||reads(&ID3D11DeviceContext::HSGetShaderResources)||reads(&ID3D11DeviceContext::DSGetShaderResources);
}
}
