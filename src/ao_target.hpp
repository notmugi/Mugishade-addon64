#pragma once
#include <iterator>
// ReShade's D3D11 effect permutation copies subresource zero, not the whole
// texture. Other allocated mips do not invalidate a mip-zero RTV.
inline bool sceneRT0(ID3D11RenderTargetView *rt, UINT w,UINT h){
    if(!rt || !w || !h)return false;
    D3D11_RENDER_TARGET_VIEW_DESC v;rt->GetDesc(&v);
    if(v.ViewDimension!=D3D11_RTV_DIMENSION_TEXTURE2D || v.Texture2D.MipSlice!=0)return false;
    switch(v.Format){case DXGI_FORMAT_R16G16B16A16_FLOAT:case DXGI_FORMAT_R11G11B10_FLOAT:
    case DXGI_FORMAT_R10G10B10A2_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM:case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_R16G16B16A16_UNORM:case DXGI_FORMAT_R32G32B32A32_FLOAT:break;
    default:return false;}
    Microsoft::WRL::ComPtr<ID3D11Resource> res;rt->GetResource(&res);Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
    if(!res || FAILED(res.As(&tex)))return false;D3D11_TEXTURE2D_DESC d;tex->GetDesc(&d);
    return d.Width==w && d.Height==h && d.ArraySize==1 && d.SampleDesc.Count==1;
}
// Only accept raster regions that contain every target pixel center. A projection
// jitter can give a full-frame single-sample viewport a fractional origin.
inline bool sceneCoverage(ID3D11DeviceContext *ctx,UINT w,UINT h,D3D11_VIEWPORT &first,UINT &count,const char *&reason){
    D3D11_VIEWPORT v[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
    count=UINT(std::size(v));ctx->RSGetViewports(&count,v);first=v[0];
    if(!w || !h || !count || count>std::size(v)){reason="viewport count";return false;}
    for(UINT i=0;i<count;++i){auto &p=v[i];if(!(p.TopLeftX>-.5f && p.TopLeftX<=.5f && p.TopLeftY>-.5f && p.TopLeftY<=.5f && p.Width==float(w) && p.Height==float(h))){reason="viewport region";return false;}}
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> rs;ctx->RSGetState(&rs);D3D11_RASTERIZER_DESC d{};if(rs)rs->GetDesc(&d);
    if(d.ScissorEnable){D3D11_RECT rect[std::size(v)]{};UINT n=UINT(std::size(rect));ctx->RSGetScissorRects(&n,rect);if(n<count){reason="missing scissor";return false;}for(UINT i=0;i<count;++i)if(rect[i].left>0 || rect[i].top>0 || rect[i].right<LONG(w) || rect[i].bottom<LONG(h)){reason="partial scissor";return false;}}
    return true;
}
