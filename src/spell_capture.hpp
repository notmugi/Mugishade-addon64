#pragma once
#include <d3d11_1.h>
#include <cstdint>
#include <wrl/client.h>
#include <cstring>
struct SpellCapture {
    struct Key {UINT zone=0,cut=0;bool matches(Key k)const{return zone && zone==k.zone && cut==k.cut;}};
    struct Filter {float spheres[32][4]{};};
    template<class T>using Ptr=Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D11ShaderResourceView> inactive;
    // ReShade substitutes an R16_FLOAT placeholder for a null binding; its missing
    // alpha can read as one. Supply an actual zero-filled RGBA texture even on reset.
    ID3D11ShaderResourceView *binding(ID3D11DeviceContext *ctx){
        if(!inactive){Ptr<ID3D11Device>d;ctx->GetDevice(&d);D3D11_TEXTURE2D_DESC t{};
            t.Width=16;t.Height=t.ArraySize=t.MipLevels=t.SampleDesc.Count=1;t.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;t.BindFlags=D3D11_BIND_SHADER_RESOURCE;t.Usage=D3D11_USAGE_IMMUTABLE;
            float zero[64]{};D3D11_SUBRESOURCE_DATA data{zero,sizeof zero};Ptr<ID3D11Texture2D>image;
            if(FAILED(d->CreateTexture2D(&t,&data,&image))||FAILED(d->CreateShaderResourceView(image.Get(),nullptr,&inactive)))return nullptr;}
        return inactive.Get();}
};
