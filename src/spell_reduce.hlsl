// Private Apricot MRT: sum(luminance, luminance*eyeDepth, luminance*eyeDepth^2).
Texture2D<float4> moments:register(t0), camera:register(t1), tiles:register(t2),previous:register(t3);
RWTexture2D<float4> result:register(u0);
cbuffer Limits:register(b0){float4 placed[32];float4 player;float delta;uint history,placedCount,actionCount;float4 ends[16];}
groupshared float4 sums[64];groupshared float2 depths[64];
float4 row(uint i){return camera.Load(int3(i,0,0));}
[numthreads(8,8,1)]void Tile(uint3 group:SV_GroupID,uint2 thread:SV_GroupThreadID,uint id:SV_GroupIndex){
 uint w,h;moments.GetDimensions(w,h);uint2 sz=uint2(w,h),grid=uint2(32,16),lo=group.xy*sz/grid,hi=(group.xy+1)*sz/grid;
 float e=row(8).x;bool validE=e>1e-4 && e<1e4;float gain=validE?rcp(e*e):0;float4 sum=0;float2 zsum=0;float3 eye=row(7).xyz;
 for(uint y=lo.y+2*thread.y;y<hi.y;y+=16)for(uint x=lo.x+2*thread.x;x<hi.x;x+=16){float3 m=moments.Load(int3(x,y,0)).xyz;if(!(m.x>0))continue;float light=m.x*gain;if(!(light>0 && light<1e30))continue;
 float d=m.y/m.x;if(!(d>=1.5 && d<100 && m.z/m.x-d*d<=4))continue;
 float2 uv=(float2(x,y)+.5)/sz;float4 clip=float4(uv*float2(2,-2)+float2(-1,1),.5,1);float3 v=float3(dot(row(3),clip),dot(row(4),clip),dot(row(5),clip));float denom=dot(row(6),clip);if(abs(denom)<1e-8)continue;v/=denom;v*=d/max(abs(v.z),1e-5);
 float3 rel=v.x*row(0).xyz+v.y*row(1).xyz+v.z*row(2).xyz;float3 pos=eye+rel;if(!(abs(pos.y-player.y)<4 && all(abs(pos.xz-player.xz)<32)))continue;
 // Lightwarden EmTileCS: reject each local world sample, not its tile centroid.
 bool inside=false;[loop]for(uint j=0;j<placedCount;++j){float4 sphere=placed[j];float3 q=pos-sphere.xyz;if(dot(q,q)<=sphere.w*sphere.w){inside=true;break;}}
 // A placed effect's bounds are not ownership. Accept tagged light near a recent
 // caster, impact or their connecting path even if both occupy the same bounds.
 if(inside){bool action=false;[loop]for(uint i=0;i<actionCount;++i){float3 from=ends[2*i].xyz,to=ends[2*i+1].xyz,axis=to-from;
    float u=saturate(dot(pos-from,axis)/max(dot(axis,axis),1e-5));float3 diff=pos-(from+u*axis);
    if(dot(diff,diff)<=36.){action=true;break;}}
    if(!action)continue;}
 float2 edge=saturate(min(uv,1-uv)/.06);float a=light*edge.x*edge.y*d*d*16*abs(row(3).x*row(4).y)/(float(w)*h);sum+=float4(rel*a,a);zsum+=a*float2(d,m.z/m.x);}
 sums[id]=sum;depths[id]=zsum;GroupMemoryBarrierWithGroupSync();for(uint n=32;n;n>>=1){if(id<n){sums[id]+=sums[id+n];depths[id]+=depths[id+n];}GroupMemoryBarrierWithGroupSync();}
 if(id==0){float wgt=sums[0].w;float3 p=sums[0].xyz/max(wgt,1e-10)+eye;float2 z=depths[0]/max(wgt,1e-10);float score=wgt/3.14159*saturate((4-abs(p.y-player.y))*.5);
 result[group.xy]=score>.002 && z.y-z.x*z.x<=4 && player.w>0?float4(p,score):0;}}
// Deterministic top eight in brightness order. Merge neighbouring tiles of a
// single glow before emitting another source. Match history in world space.
[numthreads(1,1,1)]void List(){float4 selected[8];uint count=0;
 for(uint k=0;k<8;k++){float4 best=0;for(uint i=0;i<512;i++){float4 t=tiles.Load(int3(i%32,i/32,0));if(t.w<=best.w)continue;bool fresh=true;for(uint j=0;j<count;j++)if(distance(t.xyz,selected[j].xyz)<1.5)fresh=false;if(fresh)best=t;}
 if(best.w<=0)break;selected[count++]=best;}
 for(uint k=0;k<16;k++){float4 p=0,info=0;if(k<count){p=selected[k];float strength=saturate(sqrt(p.w*.25)),radius=clamp(1.5*sqrt(p.w),.75,4);float age=0,closest=1e9;
 if(history)for(uint j=0;j<8;j++){float4 old=previous.Load(int3(j,0,0));float dist=distance(old.xyz,p.xyz);if(old.w>0 && dist<closest && dist<1.5+old.w){age=min(1000.,previous.Load(int3(j,1,0)).y+delta);closest=dist;}}
 p.w=radius;info=float4(strength,age,0,0);}result[uint2(k,0)]=p;result[uint2(k,1)]=info;}}
