#pragma once
#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <wrl/client.h>
#include <cstring>
// Reflection once at creation, never per draw. Slots are results, not identifiers.
namespace xiv {
enum Role:unsigned { unknown, prefilter, mainAO, denoise, temporal, lighting, composite, materialLighting, directionalShadow };
struct __declspec(uuid("e72b8713-c5a4-475c-a451-b224c4e87391")) Signature {
    Role role=unknown; unsigned input=0,out=0,occ=0,normal=0,camera=0,view=0,inverse=0,edge=0,diffuse=0,specular=0;
};
inline Signature identify(const void *code,size_t bytes,bool cs){
    Microsoft::WRL::ComPtr<ID3D11ShaderReflection> r;
    if(!code || bytes<32 || FAILED(D3DReflect(code,bytes,__uuidof(ID3D11ShaderReflection),reinterpret_cast<void **>(r.GetAddressOf()))))return {};
    D3D11_SHADER_DESC d{};if(FAILED(r->GetDesc(&d)) || d.Version!=(cs?0x50050u:0x50u))return {};
    auto bind=[&](const char *name,D3D_SHADER_INPUT_TYPE type,unsigned *slot=nullptr){D3D11_SHADER_INPUT_BIND_DESC b{};
        if(FAILED(r->GetResourceBindingDescByName(name,&b)) || b.Type!=type || b.BindCount!=1)return false;
        if(type!=D3D_SIT_CBUFFER && (b.Dimension!=D3D_SRV_DIMENSION_TEXTURE2D || b.ReturnType!=D3D_RETURN_TYPE_FLOAT))return false;
        if(slot)*slot=b.BindPoint;return true;};
    auto t=[&](const char *n,unsigned *v=nullptr){return bind(n,D3D_SIT_TEXTURE,v);};
    auto u=[&](const char *n,unsigned *v=nullptr){return bind(n,D3D_SIT_UAV_RWTYPED,v);};Signature s;
    if(cs){unsigned x,y,z;r->GetThreadGroupSize(&x,&y,&z);if(x!=8 || y!=8 || z!=1)return {};
        if(t("g_HistoryTexture.T") && t("g_VelocityBuffer.T") && t("g_CurrentAOTexture.T",&s.input) && t("g_PrvDepthBuffer.T") && t("g_SamplerDepth.T") && u("tTexture17",&s.out))s.role=temporal;
        else if(t("g_SourceAOTerm.T",&s.input) && t("g_SourceEdges.T",&s.edge) && u("tTexture15",&s.out))s.role=denoise;
        else if(t("g_PrefilterDepth.T",&s.input) && t("g_srcHilbertLUT.T") && t("g_srcNormalmap.T",&s.normal) && u("tTexture15",&s.out) && u("tTexture16",&s.edge) && bind("g_CameraParameter",D3D_SIT_CBUFFER,&s.camera))s.role=mainAO;
        else if(t("g_SamplerDepth.T",&s.input) && u("tTexture10",&s.out) && u("tTexture11") && u("tTexture12") && u("tTexture13") && u("tTexture14"))s.role=prefilter;
        return s;
    }
    // Slots come from reflection. Validate the retail directionalshadow parameter ABI
    // before exposing its view-space projection to the mist pass.
    if(t("g_SamplerShadow.T",&s.out) && t("g_SamplerDepth.T",&s.input) && bind("g_DirectionalShadowParameter",D3D_SIT_CBUFFER,&s.normal) && bind("g_CameraParameter",D3D_SIT_CBUFFER,&s.camera)){
        auto member=[&](const char* cb,const char* field,UINT offset,UINT rows){auto var=r->GetConstantBufferByName(cb)->GetVariableByName(cb);D3D11_SHADER_VARIABLE_DESC v{};D3D11_SHADER_TYPE_DESC m{};return SUCCEEDED(var->GetDesc(&v)) && SUCCEEDED(var->GetType()->GetMemberTypeByName(field)->GetDesc(&m)) && v.StartOffset+m.Offset==offset && m.Type==D3D_SVT_FLOAT && m.Class==(rows>1?D3D_SVC_MATRIX_ROWS:D3D_SVC_VECTOR) && m.Rows==rows && m.Columns==4;};
        D3D11_SHADER_INPUT_BIND_DESC sm{};if(SUCCEEDED(r->GetResourceBindingDescByName("g_SamplerShadow.S",&sm)) && sm.Type==D3D_SIT_SAMPLER && member("g_DirectionalShadowParameter","m_ShadowProjectionMatrix",0,4) && member("g_DirectionalShadowParameter","m_CascadeShadowOverrapParam",96,1) && member("g_CameraParameter","m_ViewMatrix",0,3)){s.edge=sm.BindPoint;s.role=directionalShadow;return s;}
    }
    // Material lighting's diffuse/specular resources are named WITHOUT the .T suffix.
    if(t("g_SamplerOcclusion.T",&s.occ) && t("g_SamplerLightDiffuse",&s.diffuse) && t("g_SamplerLightSpecular",&s.specular) && bind("g_InstanceParameter",D3D_SIT_CBUFFER) && bind("g_MaterialParameter",D3D_SIT_CBUFFER) && bind("g_PbrParameterCommon",D3D_SIT_CBUFFER) && bind("g_CameraParameter",D3D_SIT_CBUFFER,&s.camera)){s.role=materialLighting;return s;}
    if(!t("g_SamplerOcclusion.T",&s.occ) || !t("g_SamplerGBuffer.T",&s.normal) || !bind("g_CameraParameter",D3D_SIT_CBUFFER,&s.camera))return {};
    auto *var=r->GetConstantBufferByName("g_CameraParameter")->GetVariableByName("g_CameraParameter");D3D11_SHADER_VARIABLE_DESC v{};if(FAILED(var->GetDesc(&v)))return {};
    auto row=[&](const char *n,unsigned rows,unsigned &off){D3D11_SHADER_TYPE_DESC m{};if(FAILED(var->GetType()->GetMemberTypeByName(n)->GetDesc(&m)) || m.Class!=D3D_SVC_MATRIX_ROWS || m.Type!=D3D_SVT_FLOAT || m.Rows!=rows || m.Columns!=4 || m.Offset>v.Size || rows*16>v.Size-m.Offset)return false;off=v.StartOffset+m.Offset;return !(off%16);};
    if(!row("m_ViewMatrix",3,s.view)||!row("m_InverseProjectionMatrix",4,s.inverse))return {};
    if(t("g_SamplerLightDiffuse.T",&s.diffuse) && t("g_SamplerLightSpecular.T",&s.specular) && t("g_SamplerViewPosition.T") && t("g_SamplerGBuffer4.T"))s.role=composite;
    else if(t("g_SamplerDepth.T",&s.input))s.role=lighting;
    return s;
}
// Observe identities and mips, not view addresses. A producer alone never proves a consumer.
struct Surface {Microsoft::WRL::ComPtr<ID3D11Resource> resource; unsigned mip=0;DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;
    bool same(const Surface &s)const{return resource && s.resource.Get()==resource.Get() && s.mip==mip && s.format==format;}};
inline Surface srv(ID3D11ShaderResourceView *v){Surface s;if(v){D3D11_SHADER_RESOURCE_VIEW_DESC d;v->GetDesc(&d);if(d.ViewDimension==D3D11_SRV_DIMENSION_TEXTURE2D){v->GetResource(&s.resource);s.mip=d.Texture2D.MostDetailedMip;s.format=d.Format;}}return s;}
inline Surface uav(ID3D11UnorderedAccessView *v){Surface s;if(v){D3D11_UNORDERED_ACCESS_VIEW_DESC d;v->GetDesc(&d);if(d.ViewDimension==D3D11_UAV_DIMENSION_TEXTURE2D){v->GetResource(&s.resource);s.mip=d.Texture2D.MipSlice;s.format=d.Format;}}return s;}
inline Surface psSurface(ID3D11DeviceContext *ctx,UINT slot){Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> v;ctx->PSGetShaderResources(slot,1,&v);return srv(v.Get());}
inline Surface rtv(ID3D11RenderTargetView *v){Surface s;if(v){D3D11_RENDER_TARGET_VIEW_DESC d;v->GetDesc(&d);if(d.ViewDimension==D3D11_RTV_DIMENSION_TEXTURE2D){v->GetResource(&s.resource);s.mip=d.Texture2D.MipSlice;s.format=d.Format;}}return s;}
struct MaterialScene {
    Surface diffuse,specular,occ,target;
    unsigned mismatches(const Surface &d,const Surface &s,const Surface &o,const Surface &rt)const{return (!target.same(rt)) | ((!diffuse.same(d))<<1) | ((!specular.same(s))<<2) | ((!occ.same(o))<<3);}
};
struct Links {
    Surface rawDepth,depth,normal,ao,history,edges; bool main=false; unsigned filters=0;
    void dispatch(Role role,const Surface &in,const Surface &out,const Surface &edge={},const Surface &sceneNormal={}){if(role==prefilter){*this={};if(in.resource && out.resource){rawDepth=in;depth=out;}}
        else if(role==mainAO){main=depth.same(in)&&out.resource&&edge.resource&&sceneNormal.resource&&!out.same(edge);normal=main?sceneNormal:Surface{};edges=main?edge:Surface{};ao=main?out:Surface{};history={};filters=0;}
        else if(role==denoise){bool ok=main&&ao.same(in)&&edges.same(edge)&&out.resource&&!out.same(in)&&!out.same(edge);ao=ok?out:Surface{};main=ok;if(ok)++filters;history={};}
        else if(role==temporal){history=(main&&filters&&ao.same(in))?out:Surface{};}}
    void written(ID3D11Resource *dest){if(dest && (dest==rawDepth.resource.Get() || dest==normal.resource.Get() || dest==depth.resource.Get() || dest==ao.resource.Get() || dest==history.resource.Get() || dest==edges.resource.Get()))*this={};}
    bool sceneMatches(const Surface &n,const Surface *z) const {return normal.same(n) && (!z || rawDepth.same(*z));}
    bool consumed(const Surface &in)const{return main && filters && (ao.same(in)||history.same(in));}
};
}
