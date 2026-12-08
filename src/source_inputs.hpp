#pragma once
// The stock effect uses ReShade DEPTH. Only normals, decal RTs, and two camera matrices need an adapter.
struct SourceInputs {
    using SRV=ID3D11ShaderResourceView;
    ComPtr<ID3D11RenderTargetView> normals,decal,water;
    ComPtr<SRV> compositeNormal;
    LightingCapture matrices;
    Snapshot color[3]; bool camera=false, fromComposite=false, decalReady=false, waterReady=false;
    void reset(){normals.Reset();decal.Reset();water.Reset();compositeNormal.Reset();camera=fromComposite=decalReady=waterReady=false;}
    static bool desc(ID3D11View *view,UINT w,UINT h,ComPtr<ID3D11Texture2D> &t,D3D11_TEXTURE2D_DESC &d){
        ComPtr<ID3D11Resource> res;if(view)view->GetResource(&res);if(!res || FAILED(res.As(&t)))return false;
        t->GetDesc(&d);return d.Width==w && d.Height==h && d.SampleDesc.Count==1 && d.ArraySize==1 && d.MipLevels==1;
    }
    static bool copy(ID3D11DeviceContext *ctx,ID3D11View *view,DXGI_FORMAT f,Snapshot &out,UINT w,UINT h){
        ComPtr<ID3D11Texture2D> t;D3D11_TEXTURE2D_DESC d;if(!supported(f)||!desc(view,w,h,t,d))return false;
        if(!out.view || out.width!=w || out.height!=h || out.format!=f){
            Snapshot n;ComPtr<ID3D11Device> dev;ctx->GetDevice(&dev);d.Format=f;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;d.Usage=D3D11_USAGE_DEFAULT;d.CPUAccessFlags=d.MiscFlags=0;
            if(FAILED(dev->CreateTexture2D(&d,nullptr,&n.texture)) || FAILED(dev->CreateShaderResourceView(n.texture.Get(),nullptr,&n.view)))return false;
            n.width=w;n.height=h;n.format=f;out=std::move(n);
        }
        ctx->CopyResource(out.texture.Get(),t.Get());return true;
    }
    static bool copyRT(ID3D11DeviceContext *ctx,ID3D11RenderTargetView *rt,Snapshot &out,UINT w,UINT h){
        if(!rt)return false;D3D11_RENDER_TARGET_VIEW_DESC v;rt->GetDesc(&v);return v.ViewDimension==D3D11_RTV_DIMENSION_TEXTURE2D && !v.Texture2D.MipSlice && copy(ctx,rt,v.Format,out,w,h);
    }
    // Scene color may have additional mips. Only subresource zero is rendered/sampled.
    static bool copyScene(ID3D11DeviceContext *ctx,ID3D11RenderTargetView *rt,Snapshot &out,UINT w,UINT h){
        D3D11_RENDER_TARGET_VIEW_DESC v;rt->GetDesc(&v);ComPtr<ID3D11Resource> res;rt->GetResource(&res);ComPtr<ID3D11Texture2D> src;
        if(v.ViewDimension!=D3D11_RTV_DIMENSION_TEXTURE2D || v.Texture2D.MipSlice || FAILED(res.As(&src)))return false;
        D3D11_TEXTURE2D_DESC d;src->GetDesc(&d);if(d.Width!=w || d.Height!=h || d.ArraySize!=1 || d.SampleDesc.Count!=1)return false;
        if(!out.view || out.width!=w || out.height!=h || out.format!=v.Format){ComPtr<ID3D11Device> dev;ctx->GetDevice(&dev);Snapshot n;
            d.Format=v.Format;d.MipLevels=1;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;d.MiscFlags=d.CPUAccessFlags=0;d.Usage=D3D11_USAGE_DEFAULT;
            if(FAILED(dev->CreateTexture2D(&d,nullptr,&n.texture)) || FAILED(dev->CreateShaderResourceView(n.texture.Get(),nullptr,&n.view)))return false;
            n.width=w;n.height=h;n.format=v.Format;out=std::move(n);}
        ctx->CopySubresourceRegion(out.texture.Get(),0,0,0,0,src.Get(),0,nullptr);return true;
    }
    bool pendingMasks()const{return decal || water;}
    void flushMasks(ID3D11DeviceContext *ctx,UINT w,UINT h,UINT continuing=0){
        if(decal && !(continuing&2)){decalReady=copyRT(ctx,decal.Get(),color[1],w,h);decal.Reset();}
        if(water && !(continuing&8)){waterReady=copyRT(ctx,water.Get(),color[2],w,h);water.Reset();}}
    void group(ID3D11DeviceContext *ctx,UINT bits,UINT w,UINT h){
        ComPtr<ID3D11RenderTargetView> rt;ctx->OMGetRenderTargets(1,&rt,nullptr);
        ComPtr<ID3D11Texture2D> t;D3D11_TEXTURE2D_DESC d;if(!desc(rt.Get(),w,h,t,d))return;
        if(bits&1)normals=rt;if(bits&2)decal=rt;if(bits&8)water=rt;
        if((bits&4) && !camera)camera=matrices.copyCamera(ctx,1);
    }
    void lightCamera(ID3D11DeviceContext *ctx,const LightingLayout &layout,UINT w,UINT h){
        ComPtr<SRV> n;ctx->PSGetShaderResources(layout.normal,1,&n);ComPtr<ID3D11Texture2D> t;D3D11_TEXTURE2D_DESC d;
        if(desc(n.Get(),w,h,t,d) && layout.viewOffset==0 && layout.invProjOffset==224)camera=matrices.copyCamera(ctx,layout.camera);
    }
    // Known full-resolution consumer: t5 is the completed normal image, b1 is the typed camera.
    // Do not require there to have been only one lighting or position draw in the frame.
    bool composite(ID3D11DeviceContext *ctx,UINT slot,UINT w,UINT h,const char **reason=nullptr,UINT cb=1,UINT view=0,UINT inv=224){
        auto miss=[&](const char *why){if(reason)*reason=why;return false;};
        ComPtr<SRV> n;ctx->PSGetShaderResources(slot,1,&n);ComPtr<ID3D11Texture2D> t;D3D11_TEXTURE2D_DESC d;
        if(!desc(n.Get(),w,h,t,d))return miss("normal SRV dimensions/layout"); D3D11_SHADER_RESOURCE_VIEW_DESC v;n->GetDesc(&v);
        if(v.ViewDimension!=D3D11_SRV_DIMENSION_TEXTURE2D || v.Texture2D.MostDetailedMip || !supported(v.Format))return miss("normal SRV view/format");
        if(!copy(ctx,n.Get(),v.Format,color[0],w,h))return miss("normal snapshot");compositeNormal=color[0].view;
        if(!matrices.copyCamera(ctx,cb,view,inv))return miss("camera snapshot");camera=fromComposite=true;return true;
    }
    unsigned prepare(ID3D11DeviceContext *ctx,UINT w,UINT h){
        flushMasks(ctx,w,h); if(!camera || (!compositeNormal && !copyRT(ctx,normals.Get(),color[0],w,h)))return 0;
        return 1u|(decalReady?2u:0u)|(waterReady?4u:0u);
    }
};
