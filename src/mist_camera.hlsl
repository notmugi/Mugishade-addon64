// b0 is the matched composite's PS constant-buffer window. V and P are relative to it.
cbuffer Camera : register(b0) { float4 C[4096]; }
cbuffer Common : register(b2) { float4 commonRows[4]; }
cbuffer Layout : register(b1) { uint V, P; }
RWTexture2D<float4> CameraRows : register(u0);
[numthreads(8,1,1)] void main(uint x : SV_GroupIndex) {
    if(x==0) CameraRows[uint2(8,0)]=commonRows[3].x; // pinned bg_composite m_Misc2.x
    float4 row;
    if (x == 7) {
        float4 a = C[V], b = C[V + 1], c = C[V + 2];
        row = float4(-(a.xyz * a.w + b.xyz * b.w + c.xyz * c.w), 1);
    } else {
        row = C[x < 3 ? V + x : P + x - 3];
        if (x < 3) row.w = 0;
    }
    CameraRows[uint2(x, 0)] = row;
}
