// Reviewed bg_composite b1 window, rebound at compute b0 (not allocation offset 0).
// Only used with the fingerprint in composite_capture.hpp. SM5 row-major float4s.
cbuffer Camera : register(b0) { float4 C[22]; }
Texture2D<float4> viewPosition : register(t0);
RWTexture2D<float> ndcDepth : register(u0);
[numthreads(8,8,1)] void main(uint3 id : SV_DispatchThreadID) {
    uint width,height; viewPosition.GetDimensions(width,height);
    if (id.x >= width || id.y >= height) return;
    float4 p = float4(viewPosition.Load(int3(id.xy,0)).xyz,1);
    float4 clip = float4(dot(C[18],p),dot(C[19],p),dot(C[20],p),dot(C[21],p));
    float3 ndc = clip.xyz / clip.w;
    float2 expected = (float2(2u * id.xy + 1u) / float2(width,height)) * float2(1,-1) + float2(-1,1);
    // Reject incompatible sub-rects/cameras and absent projection data. Allow position
    // quantisation (RGBA16F) and ~1 texel of jitter; NaN comparisons fail closed.
    float4 q = float4(ndc,1);
    float3 restored = float3(dot(C[14],q),dot(C[15],q),dot(C[16],q)) / dot(C[17],q);
    bool valid = clip.w > 0 && ndc.z > 1.01e-6 && ndc.z <= 1 &&
        all(abs(ndc.xy - expected) <= .003 + 2.0/float2(width,height)) &&
        all(abs(restored - p.xyz) <= .001 * max(.001,abs(p.z)));
    ndcDepth[id.xy] = valid ? ndc.z : 0;
}
