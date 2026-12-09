#pragma once
// Keep the game's read-only atlas view; snapshot only the small per-draw constants.
struct MistSun {
    ComPtr<ID3D11DeviceContext> rec; ComPtr<ID3D11ComputeShader> cs; ComPtr<ID3D11ShaderResourceView> rows,atlas;
    ComPtr<ID3D11UnorderedAccessView> output; bool tried=false; unsigned count=0, observed=0;
    void reset(){count=observed=0;atlas.Reset();}
    bool prepare(ID3D11Device *dev){if(tried)return rec!=nullptr;tried=true;
        static constexpr char code[]=R"(cbuffer Light:register(b0){float4 light[8];} cbuffer Cam:register(b1){float4 eye[3];}
        cbuffer Index:register(b2){uint ix;float depthSign;} RWTexture2D<float4> rows:register(u0); [numthreads(1,1,1)] void main(uint3 id:SV_GroupID){uint i=ix;
        for(uint j=0;j<7;j++)rows[uint2(j,i)]=(j==5?float4(light[j].xyz,depthSign):light[j]); for(uint j=0;j<3;j++)rows[uint2(7+j,i)]=eye[j];})";
        ComPtr<ID3DBlob>b; D3D11_TEXTURE2D_DESC d{};d.Width=10;d.Height=8;d.ArraySize=d.MipLevels=d.SampleDesc.Count=1;d.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;d.BindFlags=D3D11_BIND_UNORDERED_ACCESS|D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D>t;return SUCCEEDED(D3DCompile(code,sizeof(code)-1,nullptr,nullptr,nullptr,"main","cs_5_0",0,0,&b,nullptr)) && SUCCEEDED(dev->CreateComputeShader(b->GetBufferPointer(),b->GetBufferSize(),nullptr,&cs)) && SUCCEEDED(dev->CreateTexture2D(&d,nullptr,&t)) && SUCCEEDED(dev->CreateShaderResourceView(t.Get(),nullptr,&rows)) && SUCCEEDED(dev->CreateUnorderedAccessView(t.Get(),nullptr,&output)) && SUCCEEDED(dev->CreateDeferredContext(0,&rec));}
    void capture(ID3D11DeviceContext *ctx,const xiv::Signature &s,UINT w,UINT h){++observed;if(count>=8)return;
        ComPtr<ID3D11ShaderResourceView> map,depth;ctx->PSGetShaderResources(s.out,1,&map);ctx->PSGetShaderResources(s.input,1,&depth);if(!map||!depth)return;
        auto image=[](ID3D11ShaderResourceView*v,D3D11_TEXTURE2D_DESC&d){D3D11_SHADER_RESOURCE_VIEW_DESC sd;v->GetDesc(&sd);ComPtr<ID3D11Resource>r;v->GetResource(&r);ComPtr<ID3D11Texture2D>t;if(sd.ViewDimension!=D3D11_SRV_DIMENSION_TEXTURE2D||sd.Texture2D.MostDetailedMip||FAILED(r.As(&t)))return false;t->GetDesc(&d);return d.SampleDesc.Count==1;};D3D11_TEXTURE2D_DESC a{},z{};if(!image(map.Get(),a)||!image(depth.Get(),z)||z.Width!=w||z.Height!=h||a.Width<128||a.Height<128)return;
        // Distinct shadow maps (e.g. character-only) must never share matrix records.
        if(atlas && atlas.Get()!=map.Get())return;
        ComPtr<ID3D11SamplerState>sam;ctx->PSGetSamplers(s.edge,1,&sam);if(!sam)return;D3D11_SAMPLER_DESC sd;sam->GetDesc(&sd);bool reversed=sd.ComparisonFunc==D3D11_COMPARISON_GREATER || sd.ComparisonFunc==D3D11_COMPARISON_GREATER_EQUAL;if(!reversed && sd.ComparisonFunc!=D3D11_COMPARISON_LESS && sd.ComparisonFunc!=D3D11_COMPARISON_LESS_EQUAL)return;
        ComPtr<ID3D11Device>dev;ctx->GetDevice(&dev);if(!prepare(dev.Get()))return;
        ComPtr<ID3D11DeviceContext1>c1,r1;ctx->QueryInterface(IID_PPV_ARGS(&c1));rec.As(&r1);
        for(UINT j=0;j<2;j++){UINT slot=j?s.camera:s.normal,first=0,n=4096;ComPtr<ID3D11Buffer>cb;if(c1)c1->PSGetConstantBuffers1(slot,1,&cb,&first,&n);else ctx->PSGetConstantBuffers(slot,1,&cb);if(!cb)return;D3D11_BUFFER_DESC d;cb->GetDesc(&d);UINT need=j?3:7;if(first>d.ByteWidth/16 || need>d.ByteWidth/16-first || n<need)return;if(first&&!r1)return;if(first)r1->CSSetConstantBuffers1(j,1,cb.GetAddressOf(),&first,&n);else rec->CSSetConstantBuffers(j,1,cb.GetAddressOf());}
        rec->CSSetShader(cs.Get(),nullptr,0);rec->CSSetUnorderedAccessViews(0,1,output.GetAddressOf(),nullptr);
        // Each draw appends one row; a 1-row UAV isn't possible for Texture2D.
        D3D11_BUFFER_DESC bd{};bd.ByteWidth=16;bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;bd.Usage=D3D11_USAGE_IMMUTABLE;
        auto &index=indices[reversed?1:0][count];if(!index){struct {UINT row;float sign;UINT pad[2];} v{count,reversed?-1.f:1.f,{}};D3D11_SUBRESOURCE_DATA init{&v};if(FAILED(dev->CreateBuffer(&bd,&init,&index)))return;}
        rec->CSSetConstantBuffers(2,1,index.GetAddressOf());rec->Dispatch(1,1,1);ComPtr<ID3D11CommandList>list;if(FAILED(rec->FinishCommandList(FALSE,&list)))return;ctx->ExecuteCommandList(list.Get(),TRUE);atlas=map;++count;
    }
    ComPtr<ID3D11Buffer> indices[2][8];
};
