// Mugi ground mist. Private opaque draw only; zero camera rows outside the route.
#include "ReShade.fxh"
namespace MugiLW {
uniform float4 Origin <source="mugi_lw_origin";>;uniform float4 SceneCamera <source="mugi_lw_scene_camera";>;
uniform float4 LookAt <source="mugi_lw_look_at";>;
uniform float3 FogWind <source="mugi_lw_fog_wind";>;uniform uint Zone <source="mugi_lw_zone";>;
uniform uint3 Environment <source="mugi_xiv_environment";>;

// centre cell X/Z, cell metres, valid
uniform float4 TerrainWindow < source = "mugi_lw_terrain_window"; >;
// zone, known cells, kind (0 terrain, 1 collision floors)
uniform uint3 TerrainState < source = "mugi_lw_terrain_state"; >;
texture2D Terrain : MUGI_LW_TERRAIN;
sampler2D TerrainPoint { Texture = Terrain; MinFilter = POINT; MagFilter = POINT; MipFilter = POINT; };
bool TerrainCell(int2 cell,out float2 h){
 int2 rel=cell-int2(TerrainWindow.xy);h=0;if(any(rel < -128)||any(rel>=128))return false;
 h=tex2Dfetch(TerrainPoint,cell&255).rg;return all(abs(h)<1e6) && (h.y>=h.x || (TerrainState.z==1 && h.x-h.y>=1.5));
}
}
uniform float MistDensity < ui_label="Bank density"; ui_type="slider"; ui_min=0.0; ui_max=1.0; ui_step=0.01; > = 0.05;
uniform float MistHeight < ui_label="Bank height (m)"; ui_type="slider"; ui_min=0.2; ui_max=4.0; ui_step=0.01; > = 1.49;
uniform float MistDrift < ui_label="Drift speed"; ui_type="slider"; ui_min=0.0; ui_max=3.0; ui_step=0.01; > = 2.75;
uniform float MistWakeSeconds < ui_label="Wake lifetime (s)"; ui_type="slider"; ui_min=0.0; ui_max=6.0; ui_step=0.01; > = 3.80;
uniform int MugiMistReset <source="mugi_mist_reset";>;
uniform float dtMs <source="frametime";>;uniform uint clockMs <source="timer";>;
uniform float2 GroundRef <source="mugi_lw_mist_ground";>;
uniform float4 Feet <source="mugi_lw_fluid_player";>;
uniform uint Movers <source="mugi_lw_disc_count";>;
uniform float4 Disc[10] <source="mugi_lw_discs";>;uniform float2 Velocity[10] <source="mugi_lw_disc_velocity";>;
texture MugiMistDepth:DEPTH;texture MugiMistCamera:MUGI_MIST_CAMERA;texture MugiMistNormal:MUGI_MIST_NORMAL;
texture MugiMistPre:MUGI_MIST_PRE;texture MugiMistNow:MUGI_MIST_NOW;
#define POINT_SAMPLER(s,t) sampler s {Texture=t;MinFilter=POINT;MagFilter=POINT;MipFilter=POINT;};
POINT_SAMPLER(MZ,MugiMistDepth) POINT_SAMPLER(MR,MugiMistCamera) POINT_SAMPLER(MN,MugiMistNormal) POINT_SAMPLER(MPre,MugiMistPre) POINT_SAMPLER(MNow,MugiMistNow)
// World-aligned cells (0.5 metres). A moving window never drags the wake along.
texture MugiMistWake {Width=128;Height=128;Format=R16F;};texture MugiMistOld {Width=128;Height=128;Format=R16F;};
texture MugiMistMeta {Width=1;Height=1;Format=RGBA32F;};
POINT_SAMPLER(WOld,MugiMistOld) POINT_SAMPLER(WNew,MugiMistWake) POINT_SAMPLER(WMeta,MugiMistMeta)
sampler WakeLinear{Texture=MugiMistWake; AddressU=WRAP;AddressV=WRAP;};
float4 row(int i){return tex2Dfetch(MR,int2(i,0));}
float4 origin(){return MugiLW::Origin.w>0?MugiLW::Origin:MugiLW::SceneCamera;}
float4 meta(){return float4(floor(Feet.xz*2),MugiLW::Zone,Feet.w);}
float WakeStep(float4 p:SV_Position):SV_Target{
 float4 m=meta(),old=tex2Dfetch(WMeta,int2(0,0));if(m.w==0||MistWakeSeconds<=0)return 0;
 int2 cell=(int2(m.xy)-64)+((int2(p.xy)-(int2(m.xy)-64))&127);float2 x=(float2(cell)+.5)*.5;
 float dt=clamp(dtMs*.001,.001,.25);float v=0;
 if(!MugiMistReset && old.w>0 && old.z==m.z && all(abs(m.xy-old.xy)<16) && all(cell>=old.xy-64) && all(cell<old.xy+64))v=max(0,tex2Dfetch(WOld,int2(p.xy)).r-dt/max(.01,MistWakeSeconds));
 for(int i=0;i<int(min(Movers,10u));i++){float2 vel=Velocity[i];float speed=length(vel);if(speed<.15 || speed>20 || abs(Disc[i].y-Feet.y)>2)continue;
 float2 a=Disc[i].xz,step=vel*dt,rel=x-a;float d=length(rel+step*saturate(-dot(rel,step)/max(.0001,dot(step,step))));float r=clamp(Disc[i].w,.35,2)+.28;
 v=max(v,(1-smoothstep(.1,r,d))*saturate(speed*1.3));}return v;
}
float WakeCopy(float4 p:SV_Position):SV_Target{return tex2Dfetch(WNew,int2(p.xy)).r;}
float4 Remember(float4 p:SV_Position):SV_Target{return meta();}
float hash(float2 p){float3 q=frac(p.xyx*float3(.1031,.11369,.13787));q+=dot(q,q.yxz+19.19);return frac((q.x+q.y)*q.z);}
float noise(float2 p){float2 c=floor(p),f=frac(p);f=f*f*(3-2*f);return lerp(lerp(hash(c),hash(c+float2(1,0)),f.x),lerp(hash(c+float2(0,1)),hash(c+1),f.x),f.y);}
// Relative view position from the matched reverse-Z depth. Use a finite near sample
// for a clear-depth ray: the far endpoint may be at infinity, but its direction isn't.
float3 viewRay(int2 px,float z){
 float2 uv=(float2(px)+.5)*float2(BUFFER_RCP_WIDTH,BUFFER_RCP_HEIGHT);
 float4 clip=float4(uv*float2(2,-2)+float2(-1,1),z,1);
 float4 v=float4(dot(row(3),clip),dot(row(4),clip),dot(row(5),clip),dot(row(6),clip));
 if(abs(v.w)<1e-9)return 0;
 return (row(0).xyz*v.x+row(1).xyz*v.y+row(2).xyz*v.z)/v.w;
}
// Lightwarden GroundCell / GroundDerive / GroundSmooth: the authoritative
// collision pair wins. Only use screen observations without a terrain feed.
// Persistent cells use absolute world heights and signed world identity.
bool mapped(){return MugiLW::TerrainWindow.w>0 && MugiLW::TerrainState.x==MugiLW::Zone;}
int2 centre(){return int2(floor(origin().xz/4.));}
int2 worldCell(int2 slot){int2 corner=centre()-16;return corner+((slot-corner)&31);}
texture MugiMistObserved {Width=32;Height=32;Format=R32U;};
storage2D<uint> ObsOut {Texture=MugiMistObserved;};sampler2D<uint> Obs {Texture=MugiMistObserved;};
texture MugiGroundKeys {Width=1;Height=1;Format=RGBA32F;}; POINT_SAMPLER(GKeys,MugiGroundKeys)
float4 GroundKey(float4 p:SV_Position):SV_Target{return float4(centre(),MugiLW::Zone,origin().w>0?(mapped()?2:1):0);}
bool retained(int2 cell,bool terrain){float4 key=tex2Dfetch(GKeys,int2(0,0));int2 rel=cell-int2(key.xy);return !MugiMistReset&&key.w==(terrain?2:1)&&key.z==MugiLW::Zone&&all(rel>=-16)&&all(rel<16);}
void ClearFloor(uint3 id:SV_DispatchThreadID){if(mapped()||GroundRef.y<=0||!retained(worldCell(int2(id.xy)),false))tex2Dstore(ObsOut,int2(id.xy),0u);}
void ObserveFloor(uint3 id:SV_DispatchThreadID){
 if(MugiLW::TerrainWindow.w>0||GroundRef.y<=0||Feet.w<=0)return;
 int2 px=int2(id.xy)*4;if(any(px+1>=int2(BUFFER_WIDTH,BUFFER_HEIGHT)))return;
 float4 o=origin();if(o.w==0||MugiLW::Environment.y!=0)return;
 float z=tex2Dfetch(MZ,px).r;if(!(z>0&&z<=1)||tex2Dfetch(MN,px).g<.82||any(tex2Dfetch(MPre,px)!=tex2Dfetch(MNow,px)))return;
 float3 delta=viewRay(px,z);if(dot(delta,delta)<.0001)return;
 float3 p=o.xyz+delta;if(!(length(p.xz-Feet.xz)<12&&abs(p.y-GroundRef.x)<.75))return;
 int2 cell=int2(floor(p.xz/4.));if(any(cell-centre() < -16)||any(cell-centre()>=16))return;
 uint v=asuint(p.y);atomicMax(ObsOut,cell&31,(v>>31)!=0?v:~(v^0x80000000u));
}
bool pairAt(int2 cell,out float2 h){
 h=0;if(any(cell-centre() < -16)||any(cell-centre()>=16))return false;
 if(mapped())return MugiLW::TerrainCell(cell,h);
 if(MugiLW::TerrainWindow.w>0||GroundRef.y<=0||Feet.w<=0)return false;
 uint v=tex2Dfetch(Obs,cell&31).r;if(!v)return false;
 float y=asfloat((v>>31)!=0?v:(~v^0x80000000u));h=float2(y,y);
 return length((float2(cell)+.5)*4.-Feet.xz)<12&&abs(y-GroundRef.x)<.75;
}
texture MugiMistField {Width=32;Height=32;Format=RGBA32F;};texture MugiMistHistory {Width=32;Height=32;Format=RGBA32F;};
POINT_SAMPLER(Field,MugiMistField) POINT_SAMPLER(Previous,MugiMistHistory)
// x: primary height, y: alternate floor, z: hollow depth, w: support.
float4 GroundSolve(float4 pix:SV_Position):SV_Target{
 int2 I=worldCell(int2(pix.xy));float2 me;if(!pairAt(I,me))return 0;
 float low=me.x,high=low,sh=0,sw=0,secondary=0;
 for(int j=-2;j<=2;j++)for(int i=-2;i<=2;i++){
  float2 h;if(!pairAt(I+int2(i,j),h))continue;
  float k=(3-abs(i))*(3-abs(j));low=min(low,h.x);high=max(high,h.x);sh+=k*h.x;sw+=k;
  if(min(abs(h.x-me.y),abs(h.y-me.y))<2.5)secondary+=k;
 }
 if(sw<12)return 0;
 float steep=smoothstep(.5,1.,(high-low)/16.);float base=lerp(sh/sw,low,steep);
 // Do not manufacture a ramp between decks or drag a bank up a lone roof.
 if(base-me.x>2.5)base=me.x;else if(me.x-base>2.5)return 0;
 float hollow=0;
 for(int k=0;k<4;k++){int2 dir=k==0?int2(1,0):k==1?int2(0,1):k==2?int2(1,1):int2(-1,1);float2 rim=base;
  for(int t=1;t<=4;t++){float2 h;if(pairAt(I+dir*t,h))rim.x=max(rim.x,h.x);if(pairAt(I-dir*t,h))rim.y=max(rim.y,h.x);}hollow=max(hollow,min(rim.x,rim.y)-base);}
 float4 cur=float4(base,me.y, min(hollow,1.5*MistHeight)*(1.-steep),1.-steep);
 if(MugiLW::TerrainState.z!=1||abs(me.x-me.y)<1.5||secondary<=sw*.5)cur.y=cur.x;
 float4 prev=tex2Dfetch(Previous,I&31);
 if(retained(I,mapped())&&prev.w>0&&cur.w>0&&abs(prev.x-cur.x)<2.5){cur.xz=lerp(prev.xz,cur.xz,.1);}
 return cur;
}
float4 KeepGround(float4 pix:SV_Position):SV_Target{return tex2Dfetch(Field,int2(pix.xy));}
float4 groundSample(int2 I){int2 r=I-centre();if(any(r < -16)||any(r>=16))return 0;return tex2Dfetch(Field,I&31);}
float4 supported(float4 t,float2 anchor,float w){float2 h=t.xy;h.y=abs(t.x-anchor.y)<abs(t.y-anchor.y)?t.x:t.y;
 float2 k=w*t.w*(1.-smoothstep(1.6,2.5,abs(h-anchor)));return float4(h*k,k);}
float4 floorsAt(float2 xz,out float hollow){float2 q=xz/4.-.5,f=frac(q);int2 I=int2(floor(q));
 float4 a=groundSample(I),b=groundSample(I+int2(1,0)),c=groundSample(I+int2(0,1)),d=groundSample(I+1);
 float4 ref=f.x<.5?(f.y<.5?a:c):(f.y<.5?b:d);hollow=lerp(lerp(a.z,b.z,f.x),lerp(c.z,d.z,f.x),f.y);
 float4 v=supported(a,ref.xy,(1-f.x)*(1-f.y))+supported(b,ref.xy,f.x*(1-f.y))+supported(c,ref.xy,(1-f.x)*f.y)+supported(d,ref.xy,f.x*f.y);
 float2 h=v.xy/max(v.zw,.0001);v.zw=smoothstep(.5,1.,v.zw)*ref.w;
 if(abs(ref.y-ref.x)<1.5)v.w=0;return float4(h,v.zw);
}
// Exact vertical integral of a constant layer followed by an exponential tail.
// Endpoints on the opaque surface clip this integral, not a sample centre.
float primitive(float y,float top,float H){return min(y,top)+H*(1.-exp(-max(y-top,0.)/H));}
float bank(float y,float dy,float floorY,float level,float H){float a=clamp(y-floorY,0.,level+6.*H),b=clamp(y+dy-floorY,0.,level+6.*H);
 if(abs(dy)<.001){float h=y+.5*dy-floorY;return h>=0&&h<level+6.*H?exp(-max(h-level,0.)/H):0;}
 return (primitive(b,level,H)-primitive(a,level,H))/dy;
}
texture MugiMistAir { Width=(BUFFER_WIDTH+1)/2;Height=(BUFFER_HEIGHT+1)/2;Format=RG32F;};POINT_SAMPLER(MAir,MugiMistAir)
float2 integratePixel(int2 px){
 float4 o=origin();if(MugiLW::Environment.y!=0||o.w<=0||MistDensity<=0||dot(row(0).xyz,row(0).xyz)<.9)return 0;
 float z=tex2Dfetch(MZ,px).r;if(!(z>=0&&z<=1))return 0;
 float3 ray=viewRay(px,z==0?.5:z);float dist=length(ray);if(!(dist>1e-5))return 0;ray/=dist;
 if(MugiLW::LookAt.w>0&&MugiLW::Origin.w>0){float4 axis=float4(0,0,.5,1);float cz=dot(row(5),axis)*dot(row(6),axis);float3 look=MugiLW::LookAt.xyz-o.xyz;if(dot(look,look)<1e-6||dot(normalize(look),sign(cz)*row(2).xyz)<.975)return 0;}
 float2 wind=(MugiLW::FogWind.z==1?clamp(MugiLW::FogWind.xy,-5,5):float2(.8,.32))*(-float(clockMs)*.000075*MistDrift);
 // Partition in world XZ, not at camera-centred radii. Each interval has
 // continuous optical thickness even when the ray crosses a grid corner.
 float reach=z==0?1e5:dist,total=0,H=max(.04,MistHeight/3.);
 // The moving window fades continuously inside its shortest fully populated side.
 float2 corner=o.xz-60.;
 float2 border=float2(ray.x>=0?corner.x+120.:corner.x,ray.z>=0?corner.y+120.:corner.y);
 if(abs(ray.x)>1e-6)reach=min(reach,(border.x-o.x)/ray.x);if(abs(ray.z)>1e-6)reach=min(reach,(border.y-o.z)/ray.z);
 float2 vel=ray.xz,period=1./max(abs(vel),.000001),fractPos=frac(o.xz);
 float2 edge=float2(vel.x>=0?1.-fractPos.x:fractPos.x,vel.y>=0?1.-fractPos.y:fractPos.y)*period;
 float t=0;
 for(int i=0;i<140&&t<reach;i++){
  float end=min(reach,min(edge.x,edge.y)),ds=end-t;float3 p=o.xyz+ray*((t+end)*.5);
  if(ds>.00001){float hollow;float4 h=floorsAt(p.xz,hollow);
   if(h.z+h.w>0){float2 q=p.xz*.12+wind;float nl=.65*noise(q)+.35*noise(2.03*q+float2(19.1,3.9));
    float sampleY=clamp(p.y,h.x,h.x+6.*H);float roll=(3.*(nl-.5)+1.5*(noise(2.6*q+float2(5.7,31.3)+sampleY*.12)-.5))*H;
    float level=max(0.,.1+roll),y=o.y+t*ray.y,dy=ds*ray.y;
    float m=h.z*bank(y,dy,h.x,level,H);if(hollow>0)m=max(m,h.z*saturate(hollow/H)*bank(y,dy,h.x,hollow,H));
    if(h.w>0)m=max(m,h.w*bank(y,dy,h.y,level,H));
    if(Feet.w>0&&all(abs(p.xz-Feet.xz)<31)&&abs(p.y-Feet.y)<3)m*=1.-.93*tex2Dlod(WakeLinear,float4(p.xz/64,0,0)).r;
    total+=ds*m*(.35+1.3*saturate((nl-.25)*2.))*smoothstep(0.,12.,min(min(p.x-corner.x,corner.x+120.-p.x),min(p.z-corner.y,corner.y+120.-p.z)));
   }}
  edge+=float2(edge.x<=end?period.x:0.,edge.y<=end?period.y:0.);t=end;
 }
 return float2(min(.86,1-exp(-total*.53*MistDensity)),z);
}
float2 Integrate(float4 pix:SV_Position,float2 uv:TEXCOORD):SV_Target{return integratePixel(min(int2(uv*float2(BUFFER_WIDTH,BUFFER_HEIGHT)),int2(BUFFER_WIDTH-1,BUFFER_HEIGHT-1)));}
float4 DrawMist(float4 pix:SV_Position,float2 uv:TEXCOORD):SV_Target{
 float z=tex2Dfetch(MZ,int2(pix.xy)).r;float2 at=uv*float2((BUFFER_WIDTH+1)/2,(BUFFER_HEIGHT+1)/2)-.5;int2 base=int2(floor(at));float2 f=frac(at);float opacity=0,weights=0;
 [unroll]for(int k=0;k<4;k++){int2 d=int2(k&1,k>>1);float2 tap=tex2Dfetch(MAir,clamp(base+d,0,int2((BUFFER_WIDTH-1)/2,(BUFFER_HEIGHT-1)/2))).rg;float2 b=lerp(1-f,f,float2(d));float weight=b.x*b.y*saturate(1-abs(tap.y-z)/max(.000001,z*.035));opacity+=weight*tap.x;weights+=weight;}
 // At silhouettes the low-res footprint may not contain the correct surface.
 if(weights<.12)opacity=integratePixel(int2(pix.xy)).x;else opacity/=weights;if(!(opacity>.0005))discard;float3 src=tex2Dfetch(ReShade::BackBuffer,int2(pix.xy)).rgb;return float4(lerp(src,max(src,float3(.52,.58,.61)),opacity),1);
}
technique Mugi_Ground_Mist <ui_label="Mugi Ground Mist";ui_tooltip="Outdoor ground mist at night or during rain, snow or fog.";>{
 pass{VertexShader=PostProcessVS;PixelShader=WakeStep;RenderTarget=MugiMistWake;}
 pass{VertexShader=PostProcessVS;PixelShader=WakeCopy;RenderTarget=MugiMistOld;}
 pass{VertexShader=PostProcessVS;PixelShader=Remember;RenderTarget=MugiMistMeta;}
 pass{ComputeShader=ClearFloor<8,8>;DispatchSizeX=4;DispatchSizeY=4;}
 pass{ComputeShader=ObserveFloor<8,8>;DispatchSizeX=(BUFFER_WIDTH+31)/32;DispatchSizeY=(BUFFER_HEIGHT+31)/32;}
 pass{VertexShader=PostProcessVS;PixelShader=GroundSolve;RenderTarget=MugiMistField;}
 pass{VertexShader=PostProcessVS;PixelShader=KeepGround;RenderTarget=MugiMistHistory;}
 pass{VertexShader=PostProcessVS;PixelShader=GroundKey;RenderTarget=MugiGroundKeys;}
 pass{VertexShader=PostProcessVS;PixelShader=Integrate;RenderTarget=MugiMistAir;}
 pass{VertexShader=PostProcessVS;PixelShader=DrawMist;}
}
