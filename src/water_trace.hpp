#pragma once
// The named PASS_WATER layouts agree with these input identities.
// This is NOT shader bytecode identification, nor sufficient on its own to change a draw.
struct WaterTrace {
    unsigned frames=0, seen=0, linked=0, onScene=0, afterFamily=0, afterMist=0, depthTest=0, depthWrite=0, auxiliary=0;
    struct Slots {unsigned pos,diff,spec,refract,wave;};
    static constexpr Slots layouts[]={{0,10,1,9,4},{0,11,1,10,4},{0,12,1,11,4},{0,13,1,12,4},{0,14,1,13,4},{0,15,1,14,4},{4,5,6,3,7},{5,6,7,4,8},{6,7,8,5,9}};
    static bool matches(ID3D11DeviceContext *ctx,const xiv::Surface &position,const xiv::Surface &diff,const xiv::Surface &spec){
        if(!position.resource || !diff.resource || !spec.resource)return false;
        ID3D11ShaderResourceView *views[16]{};ctx->PSGetShaderResources(0,16,views);
        bool hit=false;for(auto slots:layouts){if(views[slots.refract] && views[slots.wave] && position.same(xiv::srv(views[slots.pos])) && diff.same(xiv::srv(views[slots.diff])) && spec.same(xiv::srv(views[slots.spec]))){hit=true;break;}}
        for(auto v:views)if(v)v->Release();return hit;
    }
    void observe(ID3D11DeviceContext *ctx,const xiv::Surface &position,const xiv::Surface &diff,const xiv::Surface &spec,const xiv::Surface &scene,bool family,bool mist){
        if(!frames || !position.resource || !diff.resource || !spec.resource)return;
        ++seen;if(!matches(ctx,position,diff,spec))return;++linked;
        ID3D11RenderTargetView *rt[8]{};ComPtr<ID3D11DepthStencilView> z;ctx->OMGetRenderTargets(8,rt,&z);
        bool target=scene.same(xiv::rtv(rt[0]));bool extra=std::any_of(rt+1,rt+8,[](auto v){return v!=nullptr;});for(auto v:rt)if(v)v->Release();
        auxiliary+=extra;if(!target || extra)return;++onScene;afterFamily+=family;afterMist+=mist;
        ComPtr<ID3D11DepthStencilState> ds;UINT ref;ctx->OMGetDepthStencilState(&ds,&ref);D3D11_DEPTH_STENCIL_DESC d{};if(ds)ds->GetDesc(&d);else{d.DepthEnable=TRUE;d.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ALL;}
        depthTest+=z && d.DepthEnable;D3D11_DEPTH_STENCIL_VIEW_DESC zv{};if(z)z->GetDesc(&zv);depthWrite+=z && d.DepthEnable && d.DepthWriteMask==D3D11_DEPTH_WRITE_MASK_ALL && !(zv.Flags&D3D11_DSV_READ_ONLY_DEPTH);
    }
    void finish(){if(!frames || --frames)return;char line[300];snprintf(line,sizeof line,"Mugi water trace (binding candidates, 6 frames): inspected=%u linked=%u MRT=%u scene-only=%u after-family=%u after-mist=%u depth-test=%u depth-write-enabled=%u",seen,linked,auxiliary,onScene,afterFamily,afterMist,depthTest,depthWrite);log::message(log::level::info,line);}
};
