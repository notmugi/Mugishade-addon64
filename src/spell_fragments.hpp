#pragma once
#include <unordered_map>
#include "spell_patch.hpp"
// Device-scoped, lazily created GPU variants. An empty entry means unsupported.
struct SpellFragments {
    using Key=SpellCapture::Key;
    std::unordered_map<UINT,ComPtr<ID3D11PixelShader>> variants;
    struct Img{ComPtr<ID3D11ShaderResourceView> srv;ComPtr<ID3D11UnorderedAccessView> uav;ComPtr<ID3D11RenderTargetView> rt;
        bool make(ID3D11Device *d,UINT w,UINT h,DXGI_FORMAT fmt,bool render=false){D3D11_TEXTURE2D_DESC t{};t.Width=w;t.Height=h;t.MipLevels=t.ArraySize=t.SampleDesc.Count=1;t.Format=fmt;t.BindFlags=D3D11_BIND_SHADER_RESOURCE|(render?D3D11_BIND_RENDER_TARGET:D3D11_BIND_UNORDERED_ACCESS);ComPtr<ID3D11Texture2D> tex;Img next;
            if(FAILED(d->CreateTexture2D(&t,nullptr,&tex)) || FAILED(d->CreateShaderResourceView(tex.Get(),nullptr,&next.srv)) || (render?FAILED(d->CreateRenderTargetView(tex.Get(),nullptr,&next.rt)):FAILED(d->CreateUnorderedAccessView(tex.Get(),nullptr,&next.uav))))return false;*this=std::move(next);return true;}} moments,tiles,lists[2];
    struct Params{float spheres[32][4],player[4],dt;UINT history,placedCount,actionCount;float ends[16][4];};
    static_assert(sizeof(Params)==800 && offsetof(Params,ends)==544);
    ComPtr<ID3D11DeviceContext> rec;ComPtr<ID3D11ComputeShader> tile,list;ComPtr<ID3D11Buffer> cb;ComPtr<ID3D11ShaderResourceView> camera;
    std::unordered_map<ID3D11BlendState*,std::pair<ComPtr<ID3D11BlendState>,ComPtr<ID3D11BlendState>>> blends;
    UINT width=0,height=0,draws=0,write=0;Key key{},last{};ULONGLONG stamp=0;
#include "spell_reduce.inc"
    bool ready(ID3D11Device *d,UINT w,UINT h){if(!rec){D3D11_BUFFER_DESC b{};b.ByteWidth=sizeof(Params);b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        if(FAILED(d->CreateComputeShader(Tile,sizeof Tile,nullptr,tile.ReleaseAndGetAddressOf())) || FAILED(d->CreateComputeShader(List,sizeof List,nullptr,list.ReleaseAndGetAddressOf())) || FAILED(d->CreateBuffer(&b,nullptr,cb.ReleaseAndGetAddressOf())) || !tiles.make(d,32,16,DXGI_FORMAT_R32G32B32A32_FLOAT) || !lists[0].make(d,16,2,DXGI_FORMAT_R32G32B32A32_FLOAT) || !lists[1].make(d,16,2,DXGI_FORMAT_R32G32B32A32_FLOAT) || FAILED(d->CreateDeferredContext(0,&rec)))return false;}
        if(w!=width || h!=height){if(draws || !moments.make(d,w,h,DXGI_FORMAT_R32G32B32A32_FLOAT,true))return false;width=w;height=h;last={};}return true;}
    const char *rejectReason="none";
    bool reject(const char *why){rejectReason=why;return false;}
    template<class Draw> bool capture(ID3D11DeviceContext *c,ID3D11PixelShader *ps,UINT id,UINT family,UINT w,UINT h,ID3D11ShaderResourceView *rows,Key k,Draw draw){
        if(!k.zone || !rows || (draws && (!key.matches(k)||camera.Get()!=rows)))return reject("zone/camera");
        if(id>=std::size(stageMarkers) || spellFamily(id)!=family)return reject("shader family");
        ComPtr<ID3D11Device> d;c->GetDevice(&d);auto it=variants.find(id);
        if(it==variants.end()){
            UINT n=UINT(stageMarkers[id].size);std::vector<uint8_t> original(n);
            if(FAILED(ps->GetPrivateData(__uuidof(SpellOriginal),&n,original.data())) || n!=original.size())return reject("original bytecode");
            auto code=spell_patch::make(original.data(),n,family);ComPtr<ID3D11PixelShader> v;
            if(!code.empty())d->CreatePixelShader(code.data(),code.size(),nullptr,&v);
            it=variants.emplace(id,std::move(v)).first;
            if(!it->second)reshade::log::message(reshade::log::level::warning,"Mugishade: could not create the ability capture variant for a matched effect; drawing it normally.");
        }
        if(!it->second)return reject("variant unavailable");
        ComPtr<ID3D11BlendState> bs;FLOAT factors[4];UINT mask;c->OMGetBlendState(&bs,factors,&mask);if(!bs || !(mask&1))return reject("blend/sample mask");D3D11_BLEND_DESC b;bs->GetDesc(&b);auto &a=b.RenderTarget[0];if(b.AlphaToCoverageEnable || !a.BlendEnable || !(a.RenderTargetWriteMask&7) || a.BlendOp!=D3D11_BLEND_OP_ADD || (a.SrcBlend!=D3D11_BLEND_SRC_ALPHA && a.SrcBlend!=D3D11_BLEND_ONE) || (a.DestBlend!=D3D11_BLEND_ONE && a.DestBlend!=D3D11_BLEND_INV_SRC_ALPHA))return reject("unsupported blend");
        ComPtr<ID3D11BlendState1> b1;if(SUCCEEDED(bs.As(&b1))){D3D11_BLEND_DESC1 d1;b1->GetDesc1(&d1);for(auto &t:d1.RenderTarget)if(t.LogicOpEnable)return reject("logic blend");}
        ID3D11RenderTargetView *rt[8]{};ComPtr<ID3D11DepthStencilView> depth;c->OMGetRenderTargets(8,rt,&depth);struct Release{ID3D11RenderTargetView **r;~Release(){for(int i=0;i<8;i++)if(r[i])r[i]->Release();}} hold{rt};if(!rt[0] || std::any_of(rt+2,rt+8,[](auto p){return p!=nullptr;}))return reject("occupied target");
        ID3D11UnorderedAccessView *u[64]{};c->OMGetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,0,d->GetFeatureLevel()>=D3D_FEATURE_LEVEL_11_1?64:8,u);bool hasU=false;for(auto x:u)if(x){x->Release();hasU=true;}if(hasU)return reject("occupied UAV");
        auto &pair=blends[bs.Get()];if(!pair.second){pair.first=bs;if(!b.IndependentBlendEnable)b.RenderTarget[1]=a;b.IndependentBlendEnable=TRUE;auto &m=b.RenderTarget[2];m=a;m.RenderTargetWriteMask=7;m.SrcBlend=a.SrcBlend;m.DestBlend=m.SrcBlendAlpha=m.DestBlendAlpha=D3D11_BLEND_ONE;m.BlendOp=m.BlendOpAlpha=D3D11_BLEND_OP_ADD;if(FAILED(d->CreateBlendState(&b,&pair.second)))return reject("private blend state");}
        ComPtr<ID3D11GeometryShader> gs;ComPtr<ID3D11DomainShader> ds;c->GSGetShader(&gs,nullptr,nullptr);c->DSGetShader(&ds,nullptr,nullptr);if(gs || ds)return reject("geometry/tessellation");
        ComPtr<ID3D11ShaderResourceView> oldRows;c->PSGetShaderResources(125,1,&oldRows);if(oldRows || !ready(d.Get(),w,h))return reject("private slot/resources");if(!draws){float zero[4]{};c->ClearRenderTargetView(moments.rt.Get(),zero);camera=rows;key=k;}ID3D11RenderTargetView *out[]={rt[0],rt[1],moments.rt.Get()};c->OMSetRenderTargets(3,out,depth.Get());c->OMSetBlendState(pair.second.Get(),factors,mask);c->PSSetShaderResources(125,1,&rows);c->PSSetShader(it->second.Get(),nullptr,0);draw(c);c->PSSetShaderResources(125,1,oldRows.GetAddressOf());c->PSSetShader(ps,nullptr,0);c->OMSetBlendState(bs.Get(),factors,mask);c->OMSetRenderTargets(rt[1]?2:1,rt,depth.Get());++draws;return true;
    }
    void finish(ID3D11DeviceContext *c,Key k,const SpellCapture::Filter &f,const float *player,UINT actionCount,const float (&ends)[16][4]){if(!draws || !key.matches(k)){last={};draws=0;camera.Reset();return;}Params p{};p.actionCount=std::min(actionCount,8u);memcpy(p.ends,ends,sizeof p.ends);for(auto &sphere:f.spheres)if(sphere[3]>0)memcpy(p.spheres[p.placedCount++],sphere,sizeof sphere);memcpy(p.player,player,sizeof p.player);auto now=GetTickCount64();p.dt=std::min(.25f,float(now-stamp)*.001f);p.history=last.matches(k)&&now-stamp<=250;stamp=now;
        c->UpdateSubresource(cb.Get(),0,nullptr,&p,0,0);rec->CSSetConstantBuffers(0,1,cb.GetAddressOf());ID3D11ShaderResourceView *inputs[]={moments.srv.Get(),camera.Get()};rec->CSSetShaderResources(0,2,inputs);rec->CSSetShader(tile.Get(),nullptr,0);rec->CSSetUnorderedAccessViews(0,1,tiles.uav.GetAddressOf(),nullptr);rec->Dispatch(32,16,1);
        rec->CSSetUnorderedAccessViews(0,1,lists[write].uav.GetAddressOf(),nullptr);ID3D11ShaderResourceView *in[]={tiles.srv.Get(),lists[write^1].srv.Get()};rec->CSSetShaderResources(2,2,in);rec->CSSetShader(list.Get(),nullptr,0);rec->Dispatch(1,1,1);ComPtr<ID3D11CommandList> cmds;if(SUCCEEDED(rec->FinishCommandList(FALSE,&cmds))){c->ExecuteCommandList(cmds.Get(),TRUE);write^=1;last=k;}else{rec->ClearState();last={};}draws=0;camera.Reset();}
    ID3D11ShaderResourceView *binding(Key k)const{return last.matches(k)?lists[write^1].srv.Get():nullptr;}
};
