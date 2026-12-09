#pragma once
// LightingLayout (defined by the includer) contains byte offsets relative to the
// PS constant-buffer *binding*, not the underlying allocation. Device-local.
#include <d3d11_1.h>
#include <wrl/client.h>
#include <cstdint>
#include <utility>
#include "composite_capture.hpp"

struct LightingCapture {
    LightingCapture() = default;
    explicit LightingCapture(bool includeOrigin) : includeOrigin(includeOrigin) {}
    int status = 0;
private:
    bool includeOrigin=false; // fixed per recorder: shader, UAV and texture width must agree
    friend struct SceneJoin; // same recorder for the two-draw depth/camera + normal path
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    using SRV = ID3D11ShaderResourceView;
    struct Image {
        Ptr<ID3D11Texture2D> tex;
        Ptr<SRV> srv;
        UINT w=0, h=0;
        DXGI_FORMAT storage=DXGI_FORMAT_UNKNOWN, format=DXGI_FORMAT_UNKNOWN;
        bool ensure(ID3D11Device *d, UINT width, UINT height, DXGI_FORMAT base, DXGI_FORMAT typed, UINT extra=0) {
            if (srv && w==width && h==height && storage==base && format==typed) return true;
            D3D11_TEXTURE2D_DESC t{}; t.Width=width; t.Height=height; t.ArraySize=t.MipLevels=t.SampleDesc.Count=1;
            t.Format=base; t.BindFlags=D3D11_BIND_SHADER_RESOURCE|extra;
            D3D11_SHADER_RESOURCE_VIEW_DESC v{}; v.Format=typed; v.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D; v.Texture2D.MipLevels=1;
            Image next;
            if (FAILED(d->CreateTexture2D(&t,nullptr,&next.tex)) || FAILED(d->CreateShaderResourceView(next.tex.Get(),&v,&next.srv))) return false;
            next.w=width; next.h=height; next.storage=base; next.format=typed;
            *this=std::move(next); return true;
        }
    } images[3];
    struct Inputs {
        Ptr<SRV> srv[2]; Ptr<ID3D11Buffer> cb;
        UINT first=0, count=D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT, view=0, proj=0;
        bool same(const Inputs &b) const {
            return srv[0].Get()==b.srv[0].Get() && srv[1].Get()==b.srv[1].Get() && cb.Get()==b.cb.Get() &&
                first==b.first && count==b.count && view==b.view && proj==b.proj;
        }
    } seen;
    Ptr<ID3D11DeviceContext> recorder;
    Ptr<ID3D11ComputeShader> cs;
    Ptr<ID3D11Buffer> indices;
    UINT indexV=0, indexP=0;
    Ptr<ID3D11UnorderedAccessView> cameraUAV;
    static bool normalFormat(DXGI_FORMAT f) {
        switch (f) {
        case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: case DXGI_FORMAT_R8G8B8A8_SNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8X8_UNORM: case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        case DXGI_FORMAT_R10G10B10A2_UNORM: case DXGI_FORMAT_R11G11B10_FLOAT:
        case DXGI_FORMAT_R16G16B16A16_UNORM: case DXGI_FORMAT_R16G16B16A16_SNORM: case DXGI_FORMAT_R16G16B16A16_FLOAT:
        case DXGI_FORMAT_R32G32B32A32_FLOAT: return true;
        default: return false;
        }
    }
    static bool depthFormat(DXGI_FORMAT f) {
        return f==DXGI_FORMAT_R32_FLOAT || f==DXGI_FORMAT_R16_UNORM || f==DXGI_FORMAT_R24_UNORM_X8_TYPELESS || f==DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    }
    static constexpr UINT restricted=D3D11_RESOURCE_MISC_RESTRICTED_CONTENT|D3D11_RESOURCE_MISC_HW_PROTECTED|D3D11_RESOURCE_MISC_GUARDED|D3D11_RESOURCE_MISC_TILED;
    static constexpr bool fits(UINT first, UINT count, UINT bytes, UINT row, UINT n) {
        return count<=D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT && n<=count && row<=count-n &&
            uint64_t(first)+row+n<=bytes/16;
    }
    bool prepareCamera(ID3D11Device *dev, UINT v, UINT p) {
        // Offline vkd3d-compiler 2.1, cs_5_0, signature + token sections only; b0 marked dynamicIndexed:
        // cbuffer Camera:register(b0){float4 C[4096];}; cbuffer Layout:register(b1){uint V,P;};
        // RWTexture2D<float4> O:register(u0); [numthreads(7,1,1)] void main(uint x:SV_GroupIndex){
        // uint i=x<3?V+x:P+x-3; float4 row=C[i]; if(x<3)row.w=0; O[uint2(x,0)]=row; }
        static constexpr uint32_t code[]={
            0x43425844,0x5f04cf10,0x7337fe60,0x3698516d,0xe8b37523,0x00000001,0x00000204,0x00000003,
            0x0000002c,0x0000003c,0x0000004c,0x4e475349,0x00000008,0x00000000,0x00000008,0x4e47534f,
            0x00000008,0x00000000,0x00000008,0x52444853,0x000001b0,0x00050050,0x0000006c,0x0400009b,
            0x00000007,0x00000001,0x00000001,0x04000859,0x00208e46,0x00000000,0x00001000,0x04000059,
            0x00208e46,0x00000001,0x00000001,0x0400189c,0x0011e001,0x00000000,0x00005555,0x0200005f,
            0x00024012,0x02000068,0x00000002,0x0600004f,0x00100012,0x00000000,0x00024006,0x00004001,
            0x00000003,0x0700001e,0x00100022,0x00000000,0x00208006,0x00000001,0x00000000,0x00024006,
            0x0700001e,0x00100042,0x00000000,0x00208556,0x00000001,0x00000000,0x00024006,0x0700001e,
            0x00100042,0x00000000,0x00100aa6,0x00000000,0x00004001,0xfffffffd,0x09000037,0x00100022,
            0x00000000,0x00100006,0x00000000,0x00100556,0x00000000,0x00100aa6,0x00000000,0x07000036,
            0x001000f2,0x00000001,0x04208e46,0x00000000,0x0010001a,0x00000000,0x0b000037,0x00100012,
            0x00000000,0x00100006,0x00000000,0x00004001,0x00000000,0x04208ff6,0x00000000,0x0010001a,
            0x00000000,0x05000036,0x00100082,0x00000001,0x00100006,0x00000000,0x05000036,0x001000f2,
            0x00000000,0x00100e46,0x00000001,0x04000036,0x00100012,0x00000001,0x00024006,0x05000036,
            0x00100022,0x00000001,0x00004001,0x00000000,0x05000036,0x00100032,0x00000001,0x00100046,
            0x00000001,0x070000a4,0x0011e0f2,0x00000000,0x00100046,0x00000001,0x00100e46,0x00000000,
            0x0100003e,
        };
        static constexpr uint32_t mistCode[]={
#include "mist_camera.inc"
        };
        if (!cs && FAILED(dev->CreateComputeShader(includeOrigin?mistCode:code,includeOrigin?sizeof(mistCode):sizeof(code),nullptr,&cs))) return false;
        if (!recorder && FAILED(dev->CreateDeferredContext(0,&recorder))) return false;
        auto f=DXGI_FORMAT_R32G32B32A32_FLOAT;
        if (!images[2].ensure(dev,includeOrigin?9:7,1,f,f,D3D11_BIND_UNORDERED_ACCESS)) return false;
        if (!cameraUAV && FAILED(dev->CreateUnorderedAccessView(images[2].tex.Get(),nullptr,&cameraUAV))) return false;
        if (indices && indexV==v && indexP==p) return true;
        UINT rows[]={v,p,0,0}; D3D11_SUBRESOURCE_DATA data{}; data.pSysMem=rows;
        D3D11_BUFFER_DESC b{}; b.ByteWidth=sizeof(rows); b.Usage=D3D11_USAGE_IMMUTABLE; b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        Ptr<ID3D11Buffer> next;
        if (FAILED(dev->CreateBuffer(&b,&data,&next))) return false;
        indices=std::move(next); indexV=v; indexP=p; return true;
    }
public:
    static bool unconditional(ID3D11DeviceContext *ctx) {
        Ptr<ID3D11Predicate> pred; BOOL value=FALSE; ctx->GetPredication(&pred,&value);
        return !pred;
    }
private:
    static bool fullView(ID3D11DeviceContext *ctx, UINT w, UINT h) {
        UINT n=0; ctx->RSGetViewports(&n,nullptr); if (n!=1 || !w || !h) return false;
        D3D11_VIEWPORT v; ctx->RSGetViewports(&n,&v);
        if (v.TopLeftX!=0 || v.TopLeftY!=0 || v.Width!=float(w) || v.Height!=float(h) || v.MinDepth!=0 || v.MaxDepth!=1) return false;
        Ptr<ID3D11RasterizerState> rs; ctx->RSGetState(&rs);
        if (rs) {
            D3D11_RASTERIZER_DESC r; rs->GetDesc(&r);
            if (r.ScissorEnable) {
                ctx->RSGetScissorRects(&n,nullptr); if (n!=1) return false;
                D3D11_RECT rect; ctx->RSGetScissorRects(&n,&rect);
                if (rect.left>0 || rect.top>0 || rect.right<LONG(w) || rect.bottom<LONG(h)) return false;
            }
        }
        return true;
    }
    static void cameraBinding(ID3D11DeviceContext *ctx,UINT slot,Inputs &in) {
        Ptr<ID3D11DeviceContext1> ctx1;
        if (SUCCEEDED(ctx->QueryInterface(IID_PPV_ARGS(&ctx1)))) ctx1->PSGetConstantBuffers1(slot,1,&in.cb,&in.first,&in.count);
        else ctx->PSGetConstantBuffers(slot,1,&in.cb);
    }
    static bool validCamera(const Inputs &in) {
        if (!in.cb) return false;
        D3D11_BUFFER_DESC b; in.cb->GetDesc(&b);
        return !(b.MiscFlags&restricted) && fits(in.first,in.count,b.ByteWidth,in.view,3) && fits(in.first,in.count,b.ByteWidth,in.proj,4);
    }
    bool prepareImage(ID3D11Device *dev,UINT i,SRV *srv,UINT w,UINT h,Ptr<ID3D11Texture2D> &src) {
        if (!srv) return false;
        D3D11_SHADER_RESOURCE_VIEW_DESC v; srv->GetDesc(&v);
        if (v.ViewDimension!=D3D11_SRV_DIMENSION_TEXTURE2D || v.Texture2D.MostDetailedMip || !(i ? depthFormat(v.Format) : normalFormat(v.Format))) return false;
        Ptr<ID3D11Resource> res; srv->GetResource(&res);
        if (FAILED(res.As(&src))) return false;
        D3D11_TEXTURE2D_DESC t; src->GetDesc(&t);
        if (t.MipLevels!=1 || t.ArraySize!=1 || t.SampleDesc.Count!=1 || t.SampleDesc.Quality || (t.MiscFlags&restricted) ||
            (w && (w!=t.Width || h!=t.Height))) return false;
        // Typeless depth storage + original typed SRV, never a partially typed texture.
        return images[i].ensure(dev,t.Width,t.Height,t.Format,v.Format);
    }
    bool snapshotCamera(ID3D11DeviceContext *ctx,ID3D11Device *dev,const Inputs &in,ID3D11Texture2D *depthSrc,ID3D11Texture2D *normalSrc=nullptr,CompositeCapture *project=nullptr,SRV *position=nullptr,bool pinnedCommon=false) {
        if (!prepareCamera(dev,in.view,in.proj)) return false;
        Ptr<ID3D11DeviceContext1> rec1;
        if (in.first && FAILED(recorder.As(&rec1))) return false;
        if (normalSrc) recorder->CopyResource(images[0].tex.Get(),normalSrc);
        if (depthSrc) recorder->CopyResource(images[1].tex.Get(),depthSrc);
        // When first==0 the shader's only accessed rows have already passed both range checks;
        // a base D3D11 binding is sufficient even for a shorter PS window.
        if (in.first) rec1->CSSetConstantBuffers1(0,1,in.cb.GetAddressOf(),&in.first,&in.count);
        else recorder->CSSetConstantBuffers(0,1,in.cb.GetAddressOf());
        if(includeOrigin && pinnedCommon){Inputs common;cameraBinding(ctx,0,common);D3D11_BUFFER_DESC b{};if(common.cb)common.cb->GetDesc(&b);
            if(common.cb && !(b.MiscFlags&restricted) && fits(common.first,common.count,b.ByteWidth,3,1)){
                if(!common.first)recorder->CSSetConstantBuffers(2,1,common.cb.GetAddressOf());
                else if(SUCCEEDED(recorder.As(&rec1)))rec1->CSSetConstantBuffers1(2,1,common.cb.GetAddressOf(),&common.first,&common.count);
            }} // null b2 reads zero: only the spell source fails closed
        recorder->CSSetConstantBuffers(1,1,indices.GetAddressOf());
        recorder->CSSetUnorderedAccessViews(0,1,cameraUAV.GetAddressOf(),nullptr);
        recorder->CSSetShader(cs.Get(),nullptr,0); recorder->Dispatch(1,1,1);
        if(project)project->record(recorder.Get(),position);
        Ptr<ID3D11CommandList> list;
        if (FAILED(recorder->FinishCommandList(FALSE,&list))) { recorder.Reset(); return false; }
        // Private recorder starts/ends at defaults. TRUE restores all game context state,
        // including ranged CBs, dynamic linkage, predication and any aliased view bindings.
        ctx->ExecuteCommandList(list.Get(),TRUE);
        return true;
    }
public:
    bool matches(UINT w,UINT h) const { return images[0].w==w && images[0].h==h; }
    void reset() { seen={}; status=0; } // keep allocations, not game bindings
    SRV *normal() const { return status==1 ? images[0].srv.Get() : nullptr; }
    SRV *depth() const { return status==1 ? images[1].srv.Get() : nullptr; }
    SRV *camera() const { return status==1 ? images[2].srv.Get() : nullptr; }

    // Snapshot the raw, typed input BEFORE XIV's prefilter; later clears must not affect XeGTAO.
    SRV *copyRawDepth(ID3D11DeviceContext *ctx,SRV *view,UINT w,UINT h){
        Ptr<ID3D11Device> dev;ctx->GetDevice(&dev);Ptr<ID3D11Texture2D> src;
        if(!w || !h || !prepareImage(dev.Get(),1,view,w,h,src))return nullptr;
        ctx->CopyResource(images[1].tex.Get(),src.Get());return images[1].srv.Get();
    }
    SRV *copyCharacterDepth(ID3D11DeviceContext *ctx,ID3D11DepthStencilView *dsv,UINT w,UINT h){
        if(!dsv || !w || !h)return nullptr;D3D11_DEPTH_STENCIL_VIEW_DESC v;dsv->GetDesc(&v);
        if(v.ViewDimension!=D3D11_DSV_DIMENSION_TEXTURE2D || v.Texture2D.MipSlice)return nullptr;
        DXGI_FORMAT storage,typed;
        switch(v.Format){case DXGI_FORMAT_D24_UNORM_S8_UINT:storage=DXGI_FORMAT_R24G8_TYPELESS;typed=DXGI_FORMAT_R24_UNORM_X8_TYPELESS;break;
        case DXGI_FORMAT_D32_FLOAT:storage=DXGI_FORMAT_R32_TYPELESS;typed=DXGI_FORMAT_R32_FLOAT;break;
        case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:storage=DXGI_FORMAT_R32G8X24_TYPELESS;typed=DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;break;
        case DXGI_FORMAT_D16_UNORM:storage=DXGI_FORMAT_R16_TYPELESS;typed=DXGI_FORMAT_R16_UNORM;break;default:return nullptr;}
        Ptr<ID3D11Resource> res;dsv->GetResource(&res);Ptr<ID3D11Texture2D> t;if(FAILED(res.As(&t)))return nullptr;
        D3D11_TEXTURE2D_DESC d;t->GetDesc(&d);if(d.Width!=w || d.Height!=h || d.ArraySize!=1 || d.MipLevels!=1 || d.SampleDesc.Count!=1 || (d.MiscFlags&restricted))return nullptr;
        Ptr<ID3D11Device> dev;ctx->GetDevice(&dev);if(!images[1].ensure(dev.Get(),w,h,storage,typed))return nullptr;
        ctx->CopyResource(images[1].tex.Get(),t.Get());return images[1].srv.Get();
    }
    bool copyCamera(ID3D11DeviceContext *ctx,UINT slot,UINT viewBytes=0,UINT invBytes=224,bool pinnedCommon=false) {
        if((viewBytes|invBytes)&15)return false;Inputs in; in.view=viewBytes/16; in.proj=invBytes/16; cameraBinding(ctx,slot,in);
        if (!validCamera(in)) return false;
        Ptr<ID3D11Device> dev; ctx->GetDevice(&dev); return snapshotCamera(ctx,dev.Get(),in,nullptr,nullptr,nullptr,nullptr,pinnedCommon);
    }
    // Only for CompositeCapture::layoutFor's pinned PS. Success means both outputs
    // were written from THIS draw and the same validated PS camera window.
    const char *copyMistWorld(ID3D11DeviceContext *ctx,const LightingLayout &l,UINT w,UINT h,CompositeCapture &project){
        Ptr<SRV> pos;ctx->PSGetShaderResources(l.depth,1,&pos);
        D3D11_SHADER_RESOURCE_VIEW_DESC v{};if(pos)pos->GetDesc(&v);
        if(v.ViewDimension!=D3D11_SRV_DIMENSION_TEXTURE2D || v.Texture2D.MostDetailedMip || !CompositeCapture::positionFormat(v.Format))return "position SRV/view format";
        Ptr<ID3D11Resource> res;pos->GetResource(&res);Ptr<ID3D11Texture2D> tex;D3D11_TEXTURE2D_DESC d{};
        if(FAILED(res.As(&tex)))return "position layout";
        tex->GetDesc(&d);
        if(d.Width!=w || d.Height!=h || d.ArraySize!=1 || d.MipLevels!=1 || d.SampleDesc.Count!=1 || d.SampleDesc.Quality || (d.MiscFlags&restricted))return "position layout";
        Inputs in;in.view=l.viewOffset/16;in.proj=l.invProjOffset/16;cameraBinding(ctx,l.camera,in);
        if(!validCamera(in))return "camera range";
        D3D11_BUFFER_DESC b;in.cb->GetDesc(&b);
        if(!CompositeCapture::fitsProjection(in.first,in.count,b.ByteWidth))return "projection range";
        Ptr<ID3D11Device> dev;ctx->GetDevice(&dev);
        if(!project.prepare(dev.Get(),w,h) || !snapshotCamera(ctx,dev.Get(),in,nullptr,nullptr,&project,pos.Get(),true))return "depth/camera recorder";
        return nullptr;
    }
    SRV *cameraRows() const { return images[2].srv.Get(); }
    void capture(ID3D11DeviceContext *ctx, const LightingLayout &l) {
        if (status>=2) return;
        bool repeat=status==1; status=2; // never publish a partial capture
        if (!ctx || ctx->GetType()!=D3D11_DEVICE_CONTEXT_IMMEDIATE || l.normal>=D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT ||
            l.depth>=D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT || l.camera>=D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT ||
            l.normal==l.depth || ((l.viewOffset|l.invProjOffset)&15)) return;
        Inputs in; in.view=l.viewOffset/16; in.proj=l.invProjOffset/16;
        ctx->PSGetShaderResources(l.normal,1,&in.srv[0]); ctx->PSGetShaderResources(l.depth,1,&in.srv[1]);
        cameraBinding(ctx,l.camera,in);
        if (repeat && !in.same(seen)) { status=3; return; }
        if (!unconditional(ctx)) return;
        if (repeat) { if (fullView(ctx,images[0].w,images[0].h)) status=1; return; }
        if (!validCamera(in)) return;
        Ptr<ID3D11Device> dev; ctx->GetDevice(&dev);
        Ptr<ID3D11Texture2D> src[2];
        if (!prepareImage(dev.Get(),0,in.srv[0].Get(),0,0,src[0]) ||
            !prepareImage(dev.Get(),1,in.srv[1].Get(),images[0].w,images[0].h,src[1]) ||
            !fullView(ctx,images[0].w,images[0].h) || !snapshotCamera(ctx,dev.Get(),in,src[1].Get(),src[0].Get())) return;
        seen=std::move(in); status=1;
    }
};
