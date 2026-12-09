Texture2D<float4> rows:register(t125); // same world camera as the reducer
float4 main(float3 world:TEXCOORD0,float4 color:COLOR):SV_Target {
 float distanceW=abs(dot(world-rows.Load(int3(7,0,0)).xyz,rows.Load(int3(2,0,0)).xyz));
 float weight=dot(max(color.rgb,0),float3(.2126,.7152,.0722));
 return float4(weight,weight*distanceW,weight*distanceW*distanceW,saturate(color.a));
}
