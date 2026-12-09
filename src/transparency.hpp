#pragma once
// Evidence for the *destination* term of intervening RT0 draws, never a
// transparent surface depth. Mixed additive/source-over runs are conservative.
struct TransparencyRun {
    enum Kind { none, additive, over, unknown } kind=none;
    void note(Kind next){if(kind==none)kind=next;else if(kind!=next)kind=unknown;}
    static Kind classify(ID3D11DeviceContext *ctx){
        ComPtr<ID3D11BlendState> state;ctx->OMGetBlendState(&state,nullptr,nullptr);if(!state)return unknown;
        D3D11_BLEND_DESC b;state->GetDesc(&b);auto &a=b.RenderTarget[0];
        if(b.AlphaToCoverageEnable || !a.BlendEnable || a.BlendOp!=D3D11_BLEND_OP_ADD ||
           (a.RenderTargetWriteMask&7)!=7 || (a.SrcBlend!=D3D11_BLEND_SRC_ALPHA && a.SrcBlend!=D3D11_BLEND_ONE))return unknown;
        if(a.DestBlend==D3D11_BLEND_ONE)return additive;
        // A' = As + (1-As) A, with D' = S + (1-As) D (straight or premultiplied RGB).
        if(a.DestBlend==D3D11_BLEND_INV_SRC_ALPHA && a.BlendOpAlpha==D3D11_BLEND_OP_ADD &&
           a.SrcBlendAlpha==D3D11_BLEND_ONE && a.DestBlendAlpha==D3D11_BLEND_INV_SRC_ALPHA && (a.RenderTargetWriteMask&8))return over;
        return unknown;
    }
};
