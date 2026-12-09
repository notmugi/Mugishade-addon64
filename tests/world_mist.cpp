// Run with tests/world_mist.sh. Exercise production D3D11 capture/commit, not ReShade FX or hook routing.
#include <d3d11_1.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
struct LightingLayout { uint32_t crc; size_t size; uint8_t digest[16]; UINT normal,depth,camera,viewOffset,invProjOffset; };
#include "lighting_capture.hpp"
using Microsoft::WRL::ComPtr;
struct Snapshot { ComPtr<ID3D11Texture2D> texture; ComPtr<ID3D11ShaderResourceView> view; UINT width=0,height=0; DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN; };
static bool supported(DXGI_FORMAT f){return f==DXGI_FORMAT_R32G32B32A32_FLOAT;}
#include "source_inputs.hpp"
#include "ao_target.hpp"
#include "family_target.hpp"
#define CHECK(x) do { if(!(x)){std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);std::exit(1);} } while(0)
#define HR(x) do { HRESULT h_=(x); if(FAILED(h_)){std::fprintf(stderr,"FAIL line %d: %s (0x%08lx)\n",__LINE__,#x,h_);std::exit(1);} } while(0)

int main(){
    ComPtr<ID3D11Device> dev; ComPtr<ID3D11DeviceContext> ctx; ComPtr<ID3D11DeviceContext1> ctx1;
    HR(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&ctx)); HR(ctx.As(&ctx1));
    struct {uint32_t crc; UINT slots[5]; size_t size; uint8_t digest[16];} maps[]={
#include "mapping.inc"
    };
    const LightingLayout *layout=nullptr;
    for(auto &m:maps) if(auto l=CompositeCapture::layoutFor(m)) {CHECK(!layout);layout=l;}
    CHECK(layout);
    constexpr UINT W=8; using Pixel=float[4]; Pixel pos[W]{}, pre[W]{}, post[W]{}, fx[W]{};
    for(UINT x=0;x<W;++x){
        pos[x][0]=float(2*x+1)/W-1; pos[x][2]=.5f;
        for(int k=0;k<3;++k){pre[x][k]=.125f;post[x][k]=x==4?.125f:.25f;fx[x][k]=float(k+1);}
        pre[x][3]=post[x][3]=float(x+1)/16;fx[x][3]=1;
    }
    pos[1][2]=0; pos[2][2]=1.5f; pos[3][0]+=1; // no depth, out of range, inconsistent projection
    fx[5][0]=std::numeric_limits<float>::infinity();fx[6][2]=std::numeric_limits<float>::quiet_NaN();
    D3D11_TEXTURE2D_DESC d{};d.Width=W;d.Height=d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
    d.Format=DXGI_FORMAT_R32G32B32A32_FLOAT; d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
    D3D11_SUBRESOURCE_DATA init{pos,sizeof pos}; ComPtr<ID3D11Texture2D> position,scene;ComPtr<ID3D11ShaderResourceView> srv;ComPtr<ID3D11RenderTargetView> target;
    HR(dev->CreateTexture2D(&d,&init,&position)); HR(dev->CreateShaderResourceView(position.Get(),nullptr,&srv));
    init.pSysMem=pre;HR(dev->CreateTexture2D(&d,&init,&scene));HR(dev->CreateRenderTargetView(scene.Get(),nullptr,&target));
    ctx->PSSetShaderResources(layout->depth,1,srv.GetAddressOf());
    // Zero rows before a nonzero D3D11.1 binding window: ignoring the offset must fail.
    UINT first=16,count=32; Pixel regs[48]{};auto C=regs+first;
    for(UINT i=0;i<4;++i){C[14+i][i]=C[18+i][i]=1;if(i<3){C[i][i]=1;C[i][3]=float(i+1);}}
    D3D11_BUFFER_DESC b{};b.ByteWidth=sizeof regs;b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    init.pSysMem=regs; ComPtr<ID3D11Buffer> camera;HR(dev->CreateBuffer(&b,&init,&camera));
    ctx1->PSSetConstantBuffers1(layout->camera,1,camera.GetAddressOf(),&first,&count);
    LightingCapture capture(true);CompositeCapture depth;
    auto grab=[&]{return capture.copyMistWorld(ctx.Get(),*layout,W,1,depth);};
    if(auto reason=grab()){std::fprintf(stderr,"FAIL capture: %s\n",reason);return 1;}
    // Immediately overwrite live resources. Both outputs must belong to the captured draw.
    Pixel zero[48]{};ctx->UpdateSubresource(camera.Get(),0,nullptr,zero,0,0);ctx->UpdateSubresource(position.Get(),0,nullptr,zero,sizeof pos,0);
    auto read=[&](ID3D11View *v,void *dst,size_t bytes){
        CHECK(v);ComPtr<ID3D11Resource> res;v->GetResource(&res);ComPtr<ID3D11Texture2D> tex,staging;HR(res.As(&tex));
        D3D11_TEXTURE2D_DESC s;tex->GetDesc(&s);CHECK(s.Width==8 && s.Height==1);s.BindFlags=0;s.Usage=D3D11_USAGE_STAGING;s.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        HR(dev->CreateTexture2D(&s,nullptr,&staging));ctx->CopyResource(staging.Get(),tex.Get());D3D11_MAPPED_SUBRESOURCE m{};
        HR(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&m));CHECK(bytes<=m.RowPitch);std::memcpy(dst,m.pData,bytes);ctx->Unmap(staging.Get(),0);
    };
    Pixel rows[8];float z[W];read(capture.cameraRows(),rows,sizeof rows);read(depth.depth(),z,sizeof z);
    for(UINT i=0;i<7;++i)for(UINT k=0;k<4;++k)CHECK(rows[i][k]==float(k==(i<3?i:i-3)));
    for(UINT k=0;k<4;++k)CHECK(rows[7][k]==(k==3?1.f:-float(k+1)));
    for(UINT x=0;x<W;++x)CHECK(z[x]==(x>=1 && x<=3?0:.5f));

    FamilyTarget ft;CHECK(ft.prepareMistWorld(ctx.Get(),target.Get(),W,1));
    CHECK(SourceInputs::copyScene(ctx.Get(),target.Get(),ft.before,W,1));ctx->UpdateSubresource(scene.Get(),0,nullptr,post,sizeof post,0);
    CHECK(SourceInputs::copyScene(ctx.Get(),target.Get(),ft.current,W,1));ctx->UpdateSubresource(ft.image.Get(),0,nullptr,fx,sizeof fx,0);
    CHECK(ft.blit(ctx.Get(),target.Get(),ft.mistValid.Get(),ft.read.Get(),depth.depth(),ft.before.view.Get(),ft.current.view.Get(),true));
    Pixel got[W];read(target.Get(),got,sizeof got);
    for(UINT x=0;x<W;++x)for(UINT k=0;k<4;++k){float want=(x==0 || x==7) && k<3?fx[x][k]:post[x][k];
        if(got[x][k]!=want){std::fprintf(stderr,"FAIL commit pixel %u channel %u: got %g expected %g\n",x,k,got[x][k],want);return 1;}}

    // Reuse the same recorders after success: retained allocations are not authorization to draw.
    ID3D11ShaderResourceView *none=nullptr;ctx->PSSetShaderResources(layout->depth,1,&none);CHECK(grab()!=nullptr);
    ctx->PSSetShaderResources(layout->depth,1,srv.GetAddressOf());UINT shortWindow=16;ctx1->PSSetConstantBuffers1(layout->camera,1,camera.GetAddressOf(),&first,&shortWindow);CHECK(grab()!=nullptr);
    std::puts("PASS DXVK: ranged same-draw camera/depth snapshots; changed valid RGB only; invalid depth/RGB and untouched pixels skipped; all alpha preserved; missing position/short camera rejected after success");
}
