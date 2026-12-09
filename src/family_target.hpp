#pragma once
#include <d3dcompiler.h>
#include "transparency.hpp"
// Render unmodified FX on a private mip-zero surface (some write 1 to alpha or
// clear the whole target between passes). Commit RGB only, never XIV's alpha.
struct FamilyTarget {
    ComPtr<ID3D11Texture2D> image; ComPtr<ID3D11RenderTargetView> rt, srgb;
    ComPtr<ID3D11ShaderResourceView> read;
    ComPtr<ID3D11DeviceContext> rec; ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps,join,seed,masked,maskedAO,mistValid,atmosphere[2]; ComPtr<ID3D11BlendState> blend;
    Snapshot world,before,current;
    UINT width=0,height=0; DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;
    bool prepare(ID3D11DeviceContext *ctx,ID3D11RenderTargetView *dest,UINT w,UINT h){
        if(!sceneRT0(dest,w,h))return false;
        D3D11_RENDER_TARGET_VIEW_DESC v;dest->GetDesc(&v);ComPtr<ID3D11Device> dev;ctx->GetDevice(&dev);
        if(!blend){
            static constexpr char code[]="Texture2D<float4> rgb:register(t0);Texture2D<float4> a:register(t1),b:register(t2),c:register(t3);float4 V(uint i:SV_VertexID):SV_Position{return float4(i==1?3:-1,i==2?-3:1,0,1);}float4 P(float4 p:SV_Position):SV_Target{return rgb.Load(int3(int2(p.xy),0));}float4 J(float4 p:SV_Position):SV_Target{int3 i=int3(int2(p.xy),0);float4 c=a.Load(i);return any(c!=b.Load(i))?c:rgb.Load(i);}float4 S(float4 p:SV_Position):SV_Target{int3 i=int3(int2(p.xy),0);float4 n=a.Load(i),w=rgb.Load(i);if(any(n!=b.Load(i))||all(n==w))discard;return w;}float4 M(float4 p:SV_Position):SV_Target{int3 i=int3(int2(p.xy),0);if(all(a.Load(i)==b.Load(i)) && any(a.Load(i)!=c.Load(i)))discard;float3 result=rgb.Load(i).rgb;if(any((asuint(result)&0x7f800000u)==0x7f800000u))discard;return float4(result,1);}float4 A(float4 p:SV_Position):SV_Target{float3 src=a.Load(int3(int2(p.xy),0)).rgb;if(any(src>1)||any(src<0))discard;return M(p);}";
            auto pixel=[&](const char *entry,ComPtr<ID3D11PixelShader> &out){ComPtr<ID3DBlob> b;return SUCCEEDED(D3DCompile(code,sizeof(code)-1,nullptr,nullptr,nullptr,entry,"ps_5_0",0,0,&b,nullptr)) && SUCCEEDED(dev->CreatePixelShader(b->GetBufferPointer(),b->GetBufferSize(),nullptr,out.ReleaseAndGetAddressOf()));};
            ComPtr<ID3DBlob> a;D3D11_BLEND_DESC d{};d.RenderTarget[0].RenderTargetWriteMask=7;
            if(FAILED(D3DCompile(code,sizeof(code)-1,nullptr,nullptr,nullptr,"V","vs_5_0",0,0,&a,nullptr)) || FAILED(dev->CreateVertexShader(a->GetBufferPointer(),a->GetBufferSize(),nullptr,vs.ReleaseAndGetAddressOf())) || !pixel("P",ps) || !pixel("J",join) || !pixel("S",seed) || !pixel("M",masked) || !pixel("A",maskedAO) || FAILED(dev->CreateDeferredContext(0,rec.ReleaseAndGetAddressOf())) || FAILED(dev->CreateBlendState(&d,&blend)))return false;
        }
        if(!rt || w!=width || h!=height || v.Format!=format){
            D3D11_TEXTURE2D_DESC d{};d.Width=w;d.Height=h;d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;d.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;d.Format=v.Format;
            DXGI_FORMAT gamma=v.Format;
            if(v.Format==DXGI_FORMAT_R8G8B8A8_UNORM){d.Format=DXGI_FORMAT_R8G8B8A8_TYPELESS;gamma=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;}
            if(v.Format==DXGI_FORMAT_B8G8R8A8_UNORM){d.Format=DXGI_FORMAT_B8G8R8A8_TYPELESS;gamma=DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;}
            D3D11_SHADER_RESOURCE_VIEW_DESC s{};s.Format=v.Format;s.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;s.Texture2D.MipLevels=1;
            ComPtr<ID3D11Texture2D> t;ComPtr<ID3D11RenderTargetView> target,g;ComPtr<ID3D11ShaderResourceView> input;
            if(FAILED(dev->CreateTexture2D(&d,nullptr,&t)) || FAILED(dev->CreateRenderTargetView(t.Get(),&v,&target)) || FAILED(dev->CreateShaderResourceView(t.Get(),&s,&input)))return false;
            if(gamma!=v.Format){v.Format=gamma;if(FAILED(dev->CreateRenderTargetView(t.Get(),&v,&g)))return false;}else g=target;
            format=s.Format;width=w;height=h;image=std::move(t);rt=std::move(target);srgb=std::move(g);read=std::move(input);
        }
        return true;
    }
    bool blit(ID3D11DeviceContext *ctx,ID3D11RenderTargetView *dest,ID3D11PixelShader *shader,ID3D11ShaderResourceView *v0,ID3D11ShaderResourceView *v1,ID3D11ShaderResourceView *v2,ID3D11ShaderResourceView *v3,bool rgbOnly){
        D3D11_VIEWPORT vp{0,0,float(width),float(height),0,1};rec->RSSetViewports(1,&vp);rec->OMSetRenderTargets(1,&dest,nullptr);rec->OMSetBlendState(rgbOnly?blend.Get():nullptr,nullptr,~0u);rec->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);rec->VSSetShader(vs.Get(),nullptr,0);rec->PSSetShader(shader,nullptr,0);ID3D11ShaderResourceView *views[]={v0,v1,v2,v3};rec->PSSetShaderResources(0,4,views);rec->Draw(3,0);
        ComPtr<ID3D11CommandList> list;if(FAILED(rec->FinishCommandList(FALSE,&list)))return false;ctx->ExecuteCommandList(list.Get(),TRUE);return true;
    }
    // World-only route: invalid projected samples are zero, NOT known sky.
    // Ignore pixels this draw did not change, even under partial primitive coverage.
    // Keep the game's alpha everywhere. Compile lazily so a
    // fallback failure cannot disable the ordinary joined family path.
    bool prepareMistWorld(ID3D11DeviceContext *ctx,ID3D11RenderTargetView *dest,UINT w,UINT h){
        if(!prepare(ctx,dest,w,h))return false;
        if(mistValid)return true;
        static constexpr char code[]="Texture2D<float4> rgbTex:register(t0);Texture2D<float> zTex:register(t1);Texture2D<float4> pre:register(t2),post:register(t3);float4 P(float4 p:SV_Position):SV_Target{int3 i=int3(int2(p.xy),0);float z=zTex.Load(i);float3 rgb=rgbTex.Load(i).rgb;if(all(asuint(pre.Load(i))==asuint(post.Load(i)))||!(z>0 && z<=1)||any((asuint(rgb)&0x7f800000u)==0x7f800000u))discard;return float4(rgb,1);}";
        ComPtr<ID3DBlob> b;ComPtr<ID3D11Device> dev;ctx->GetDevice(&dev);
        return SUCCEEDED(D3DCompile(code,sizeof(code)-1,nullptr,nullptr,nullptr,"P","ps_5_0",0,0,&b,nullptr)) && SUCCEEDED(dev->CreatePixelShader(b->GetBufferPointer(),b->GetBufferSize(),nullptr,&mistValid));
    }
    // Reconstruct world + just the matched actor writes before letting any FX sample COLOR.
    bool assemble(ID3D11DeviceContext *ctx,ID3D11RenderTargetView *dest,UINT w,UINT h){
        return prepare(ctx,dest,w,h) && SourceInputs::copyScene(ctx,dest,current,w,h) &&
            blit(ctx,rt.Get(),join.Get(),world.view.Get(),current.view.Get(),before.view.Get(),nullptr,false);
    }
    // Start atmosphere from the accepted geometry result. The private clean world
    // remains the background at intervening pixels; never invent their distance.
    bool seedMist(ID3D11DeviceContext *ctx,ID3D11RenderTargetView *dest){
        // Geometry was committed to the game RT using its own SDR/finite guards.
        // The same mip-zero RTV validated by assemble(). Copy accepted RGB directly
        // into the existing work image, then restore just the underlying world.
        ComPtr<ID3D11Resource> scene;dest->GetResource(&scene);
        ctx->CopySubresourceRegion(image.Get(),0,0,0,0,scene.Get(),0,nullptr);
        return blit(ctx,rt.Get(),seed.Get(),world.view.Get(),current.view.Get(),before.view.Get(),nullptr,false);
    }
    bool commitMist(ID3D11DeviceContext *ctx,ID3D11RenderTargetView *dest,TransparencyRun::Kind kind){
        // For normal geometry, the result is already the desired RGB. Where an
        // intervening layer survived, only transmit the change in its BACKGROUND.
        // Half floats near alpha=1 lose the remaining transmission; don't divide
        // by near-zero headroom. Only the reviewed float RGBA formats qualify.
        unsigned k=kind==TransparencyRun::additive?1:kind==TransparencyRun::over?2:0;
        if(k && !(k==1 && format==DXGI_FORMAT_R11G11B10_FLOAT) && format!=DXGI_FORMAT_R16G16B16A16_FLOAT && format!=DXGI_FORMAT_R32G32B32A32_FLOAT)k=0; // clamped RTs need not be linear sums
        if(!k)return commit(ctx,dest); // normal geometry only, without AO's SDR veto
        auto &shader=atmosphere[k-1];
        if(!shader){
            static constexpr char code[]="Texture2D<float4> fog:register(t0),cur:register(t1),pre:register(t2),world:register(t3);"
                "bool bad(float3 c){return any((asuint(c)&0x7f800000u)==0x7f800000u);}"
                "float4 P(float4 p:SV_Position):SV_Target{int3 i=int3(int2(p.xy),0);float4 w=world.Load(i),c=cur.Load(i);float3 f=fog.Load(i).rgb;"
                "if(all(c==pre.Load(i)) && any(c!=w)){float t=1;if(K==2){if(!(w.a>=0 && w.a<0.98 && c.a>=w.a && c.a<=1))discard;t=(1-c.a)/(1-w.a);}"
                "f=c.rgb+t*(f-w.rgb);}if(bad(f))discard;return float4(f,1);}";
            D3D_SHADER_MACRO defs[]={{"K",k==1?"1":"2"},{nullptr,nullptr}};ComPtr<ID3DBlob> b;ComPtr<ID3D11Device> dev;ctx->GetDevice(&dev);
            if(FAILED(D3DCompile(code,sizeof(code)-1,nullptr,defs,nullptr,"P","ps_5_0",0,0,&b,nullptr)) || FAILED(dev->CreatePixelShader(b->GetBufferPointer(),b->GetBufferSize(),nullptr,&shader)))return false;
        }
        return blit(ctx,dest,shader.Get(),read.Get(),current.view.Get(),before.view.Get(),world.view.Get(),true);
    }
    // Untouched out-of-display-range source pixels are preferable to feeding an
    // SDR AO curve's poles into the game's subsequent exposure. Mugi is separate.
    bool commit(ID3D11DeviceContext *ctx,ID3D11RenderTargetView *dest,bool opaqueAO=false){return blit(ctx,dest,opaqueAO?maskedAO.Get():masked.Get(),read.Get(),current.view.Get(),before.view.Get(),world.view.Get(),true);}
};
