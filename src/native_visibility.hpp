#pragma once
// Never change the game's AO/history allocation. Only a private, same-format copy
// is writable. The current consumer is the only draw allowed to sample this copy.
struct PrivateVisibility {
    Snapshot image; ComPtr<ID3D11RenderTargetView> target;
    template<class Draw> void substitute(ID3D11DeviceContext *ctx,UINT slot,ID3D11ShaderResourceView *original,Draw draw) const {
        withView(ctx,slot,original,image.view.Get(),draw);
    }
    template<class Draw> static void withView(ID3D11DeviceContext *ctx,UINT slot,ID3D11ShaderResourceView *original,ID3D11ShaderResourceView *ao,Draw draw){
        ctx->PSSetShaderResources(slot,1,&ao);
        draw(ctx);
        ctx->PSSetShaderResources(slot,1,&original);
    }
    bool scalarTarget(ID3D11DeviceContext *ctx,UINT w,UINT h){
        if(target && image.width==w && image.height==h && image.format==DXGI_FORMAT_R8_UNORM)return true;
        Snapshot fresh;D3D11_TEXTURE2D_DESC d{};d.Width=w;d.Height=h;d.ArraySize=d.MipLevels=d.SampleDesc.Count=1;d.Format=DXGI_FORMAT_R8_UNORM;d.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Device> dev;ctx->GetDevice(&dev);ComPtr<ID3D11RenderTargetView> rt;
        if(FAILED(dev->CreateTexture2D(&d,nullptr,&fresh.texture)) || FAILED(dev->CreateShaderResourceView(fresh.texture.Get(),nullptr,&fresh.view)) || FAILED(dev->CreateRenderTargetView(fresh.texture.Get(),nullptr,&rt)))return false;
        fresh.width=w;fresh.height=h;fresh.format=d.Format;image=std::move(fresh);target=std::move(rt);return true;
    }
    bool seed(ID3D11DeviceContext *ctx,ID3D11ShaderResourceView *src,UINT w,UINT h){
        if(!src)return false;D3D11_SHADER_RESOURCE_VIEW_DESC v;src->GetDesc(&v);
        if(v.ViewDimension!=D3D11_SRV_DIMENSION_TEXTURE2D || v.Texture2D.MostDetailedMip)return false;
        switch(v.Format){case DXGI_FORMAT_R8_UNORM: case DXGI_FORMAT_R16_FLOAT: case DXGI_FORMAT_R32_FLOAT:
        case DXGI_FORMAT_R8G8_UNORM: case DXGI_FORMAT_R16G16_FLOAT: case DXGI_FORMAT_R8G8B8A8_UNORM:case DXGI_FORMAT_R16G16B16A16_FLOAT:break;default:return false;}
        D3D11_TEXTURE2D_DESC d;ComPtr<ID3D11Texture2D> t;if(!SourceInputs::desc(src,w,h,t,d))return false;
        if(!target || image.width!=w || image.height!=h || image.format!=v.Format){
            Snapshot next;ComPtr<ID3D11Device> dev;ctx->GetDevice(&dev);d.Format=v.Format;d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
            d.Usage=D3D11_USAGE_DEFAULT;d.CPUAccessFlags=d.MiscFlags=0;ComPtr<ID3D11RenderTargetView> out;
            if(FAILED(dev->CreateTexture2D(&d,nullptr,&next.texture)) || FAILED(dev->CreateShaderResourceView(next.texture.Get(),nullptr,&next.view)) || FAILED(dev->CreateRenderTargetView(next.texture.Get(),nullptr,&out)))return false;
            next.width=w;next.height=h;next.format=v.Format;image=std::move(next);target=std::move(out);
        }
        ctx->CopyResource(image.texture.Get(),t.Get());return true;
    }
};
