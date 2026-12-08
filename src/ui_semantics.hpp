#pragma once
// Named PrimitiveUI shader family. Match the pair on the actual draw; neither
// generic texture sampling nor a projection matrix alone identifies HUD work.
namespace xiv {
struct __declspec(uuid("a1099b82-ec1f-4bc8-93d6-0e46a0ffdacc")) UiStage {};
inline bool primitiveUI(const void *code,size_t len,bool vertex){
    Microsoft::WRL::ComPtr<ID3D11ShaderReflection> r;
    if(FAILED(D3DReflect(code,len,__uuidof(ID3D11ShaderReflection),reinterpret_cast<void**>(r.GetAddressOf()))))return false;
    D3D11_SHADER_DESC d{};if(FAILED(r->GetDesc(&d)) || d.Version!=(vertex?0x10050u:0x50u))return false;
    auto cb=[&](const char *name,unsigned bytes){D3D11_SHADER_INPUT_BIND_DESC b{};D3D11_SHADER_BUFFER_DESC c{};return SUCCEEDED(r->GetResourceBindingDescByName(name,&b)) && b.Type==D3D_SIT_CBUFFER && b.BindCount==1 && SUCCEEDED(r->GetConstantBufferByName(name)->GetDesc(&c)) && c.Size==bytes;};
    if(vertex){if(!cb("g_ProjectionMatrix",64) || !cb("g_TextureParam",16) || d.BoundResources!=2)return false;}
    else {D3D11_SHADER_INPUT_BIND_DESC b{};if(!cb("g_RemapMatrix",64) || !cb("g_RemapVector",16) || FAILED(r->GetResourceBindingDescByName("g_Texture.T",&b)) || b.Type!=D3D_SIT_TEXTURE || b.Dimension!=D3D_SRV_DIMENSION_TEXTURE2D || b.ReturnType!=D3D_RETURN_TYPE_FLOAT || b.BindCount!=1 || d.OutputParameters!=1)return false;
        D3D11_SIGNATURE_PARAMETER_DESC o{};if(FAILED(r->GetOutputParameterDesc(0,&o))||_stricmp(o.SemanticName,"SV_Target")||o.Mask!=15)return false;}
    unsigned flags=0;for(UINT i=0;i<(vertex?d.OutputParameters:d.InputParameters);++i){D3D11_SIGNATURE_PARAMETER_DESC p{};if(FAILED(vertex?r->GetOutputParameterDesc(i,&p):r->GetInputParameterDesc(i,&p)) || p.ComponentType!=D3D_REGISTER_COMPONENT_FLOAT32)continue;
        if(!_stricmp(p.SemanticName,"SV_Position") && !p.SemanticIndex && p.Mask==15)flags|=1;
        if(!_stricmp(p.SemanticName,"COLOR") && !p.SemanticIndex && p.Mask==15)flags|=2;
        if(!_stricmp(p.SemanticName,"TEXCOORD") && p.SemanticIndex<3)flags|=4<<p.SemanticIndex;
    }return flags==31;
}
}
