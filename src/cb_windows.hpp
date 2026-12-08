#pragma once
#include <d3d11_1.h>
#include <wrl/client.h>
// ReShade 6.7.3 restores VS/PS/CS buffer objects via SetConstantBuffers,
// which resets a D3D11.1 subrange even when it binds the same buffer.
template<class Render> void preserveCBWindows(ID3D11DeviceContext *ctx,Render render){
    // The effect's fullscreen draws are not the game's next conditional draw.
    // ReShade's manual state block neither clears nor captures predication.
    struct Predicate {ID3D11DeviceContext *ctx;Microsoft::WRL::ComPtr<ID3D11Predicate> saved;BOOL value=FALSE;
        ~Predicate(){if(saved)ctx->SetPredication(saved.Get(),value);}} pred{ctx};
    ctx->GetPredication(&pred.saved,&pred.value);if(pred.saved)ctx->SetPredication(nullptr,FALSE);
    Microsoft::WRL::ComPtr<ID3D11DeviceContext1> c;
    if(FAILED(ctx->QueryInterface(IID_PPV_ARGS(&c)))){render();return;}
    constexpr UINT slots=D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT;
    struct Window{ID3D11Buffer *b[slots]{};UINT first[slots]{},count[slots]{};~Window(){for(auto p:b)if(p)p->Release();}} vs,ps,cs;
    c->VSGetConstantBuffers1(0,slots,vs.b,vs.first,vs.count);c->PSGetConstantBuffers1(0,slots,ps.b,ps.first,ps.count);c->CSGetConstantBuffers1(0,slots,cs.b,cs.first,cs.count);
    render();
    auto restore=[&](Window &w,auto set){for(UINT i=0;i<slots;++i)if(w.b[i] && (w.first[i] || w.count[i]!=D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT)) (c.Get()->*set)(i,1,w.b+i,w.first+i,w.count+i);};
    restore(vs,&ID3D11DeviceContext1::VSSetConstantBuffers1);restore(ps,&ID3D11DeviceContext1::PSSetConstantBuffers1);restore(cs,&ID3D11DeviceContext1::CSSetConstantBuffers1);
}
