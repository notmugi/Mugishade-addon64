#pragma once
// LightingLayout must be defined first. This is an optional depth writer for the
// existing LightingCapture recorder, NOT another normal or camera capture.
#include <d3d11.h>
#include <wrl/client.h>
#include <cstring>
#include <cstdint>
#include <utility>

struct CompositeCapture {
    // Pin the reviewed program, not simply the five resource names: RDEF includes
    // camera members that the executable itself doesn't access. A changed variant
    // needs its view-position load / normal decode / camera layout reviewed again.
    template<class Mapping> static const LightingLayout *layoutFor(const Mapping &m) {
        static constexpr LightingLayout l={0x3ed01e99u,17424,
            {0x2e,0xd1,0xa7,0xa4,0x0c,0x48,0xaf,0x3b,0xdc,0x9b,0x48,0x02,0x31,0x60,0x06,0x0c},5,10,1,0,224};
        return m.crc==l.crc && m.size==l.size && std::memcmp(m.digest,l.digest,sizeof(l.digest))==0 && m.slots[0]==l.normal ? &l : nullptr;
    }
    static bool positionFormat(DXGI_FORMAT f) {
        return f==DXGI_FORMAT_R16G16B16A16_FLOAT || f==DXGI_FORMAT_R32G32B32A32_FLOAT || f==DXGI_FORMAT_R32G32B32_FLOAT;
    }
    static constexpr bool fitsProjection(UINT first, UINT count, UINT bytes) {
        // Projection rows [18,22), inverse projection rows [14,18), relative to bound range.
        return count>=22 && count<=D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT && uint64_t(first)+22<=bytes/16;
    }
private:
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D11ComputeShader> cs;
    Ptr<ID3D11ShaderResourceView> output;
    Ptr<ID3D11UnorderedAccessView> uav;
    UINT w=0,h=0;
public:
    // One device lifetime per instance. Call on the first supported draw, after shared
    // checks for non-MSAA full-size same-resolution simple 2D inputs/ranged CB.
    bool prepare(ID3D11Device *dev, UINT width, UINT height) {
        static constexpr uint32_t code[]={
#include "composite_depth.inc"
        };
        if (!cs && FAILED(dev->CreateComputeShader(code,sizeof(code),nullptr,&cs))) return false;
        if (output && w==width && h==height) return true;
        D3D11_TEXTURE2D_DESC d{}; d.Width=width; d.Height=height;
        d.MipLevels=d.ArraySize=d.SampleDesc.Count=1; d.Format=DXGI_FORMAT_R32_FLOAT;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
        Ptr<ID3D11Texture2D> tex; Ptr<ID3D11ShaderResourceView> read; Ptr<ID3D11UnorderedAccessView> write;
        if (FAILED(dev->CreateTexture2D(&d,nullptr,&tex)) || FAILED(dev->CreateShaderResourceView(tex.Get(),nullptr,&read)) ||
            FAILED(dev->CreateUnorderedAccessView(tex.Get(),nullptr,&write))) return false;
        output=std::move(read); uav=std::move(write); w=width; h=height; return true;
    }
    // Record AFTER the seven-row camera dispatch, before FinishCommandList. CS b0 is
    // still that draw's validated camera window; no game state is touched here.
    void record(ID3D11DeviceContext *rec, ID3D11ShaderResourceView *position) const {
        rec->CSSetShaderResources(0,1,&position);
        rec->CSSetUnorderedAccessViews(0,1,uav.GetAddressOf(),nullptr);
        rec->CSSetShader(cs.Get(),nullptr,0);
        rec->Dispatch((w+7)/8,(h+7)/8,1);
    }
    // Allocation may survive frames; use only after a successful same-draw capture.
    ID3D11ShaderResourceView *depth() const { return output.Get(); }
};
// Both the bound window and the underlying allocation must contain all 22 rows.
static_assert(CompositeCapture::fitsProjection(16,32,38*16) &&
              !CompositeCapture::fitsProjection(16,32,37*16) &&
              !CompositeCapture::fitsProjection(0,21,4096*16));
