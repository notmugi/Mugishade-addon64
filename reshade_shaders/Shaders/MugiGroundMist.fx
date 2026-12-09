// Mugi ground mist. Matched world inputs, final pre-UI colour; zero camera rows outside the route.
#include "ReShade.fxh"
namespace MugiLW {
uniform float4 Origin <source="mugi_lw_origin";>;uniform float4 SceneCamera <source="mugi_lw_scene_camera";>;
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
uniform float MistWakeSeconds < ui_label="Wake lifetime (s)"; ui_type="slider"; ui_min=0.0; ui_max=60.0; ui_step=0.05; > = 3.80;
uniform float MistFluidStrength < ui_label="Fluid push"; ui_type="slider"; ui_min=0.; ui_max=2.; ui_step=.05; ui_tooltip="Momentum imparted by moving bodies. Zero restores the original stationary wake."; > = 1.0;
uniform float MistSpellPush < ui_label="Ability push"; ui_type="slider"; ui_min=0.; ui_max=40.; ui_step=.25; ui_tooltip="Outward gust from nearby rendered ability glows. Requires Fluid push. Zero disables ability forces."; > = 4.;
uniform bool MistSpellHeat < ui_label="Ability heat thins mist"; ui_tooltip="Keep a clearing under a glowing effect while it lasts, in addition to its initial burst."; > = false;
uniform float MistFluidCurl < ui_label="Wake curl"; ui_type="slider"; ui_min=0.; ui_max=1.; ui_step=.01; ui_tooltip="Reinforce small eddies at the edges of a moving trail."; > = .45;
uniform float MistBankFlow < ui_label="Bank and wisp bending"; ui_type="slider"; ui_min=0.; ui_max=2.; ui_step=.05; ui_tooltip="Bend the existing bank and wisp pattern with local fluid velocity. Zero leaves just the transported wake."; > = .8;
uniform float MistBankScale < ui_label="Bank scale (m)"; ui_type="slider"; ui_min=3.0; ui_max=40.0; ui_step=0.1; ui_tooltip="Noise spacing in world metres. Larger makes broader banks."; > = 8.333333;
uniform float MistWispScale < ui_label="Fine wisp scale (m)"; ui_type="slider"; ui_min=0.6; ui_max=5.0; ui_step=0.05; ui_tooltip="Spacing across the low, wind-stretched wisps. Independent of bank size."; > = 1.35;
uniform float MistWispStrength < ui_label="Fine wisp strength"; ui_type="slider"; ui_min=0.0; ui_max=1.0; ui_step=0.01; ui_tooltip="Break up nearby ground mist into thin strands. Zero restores the bank-only layer."; > = 0.72;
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
texture MugiMistWake {Width=128;Height=128;Format=RGBA16F;};texture MugiMistOld {Width=128;Height=128;Format=RGBA16F;};
texture MugiMistMeta {Width=1;Height=1;Format=RGBA32F;};
POINT_SAMPLER(WOld,MugiMistOld) POINT_SAMPLER(WNew,MugiMistWake) POINT_SAMPLER(WMeta,MugiMistMeta)
sampler WakeLinear{Texture=MugiMistOld;MinFilter=LINEAR;MagFilter=LINEAR; AddressU=WRAP;AddressV=WRAP;};
texture2D MugiMistSpells : MUGI_MIST_SPELLS;
POINT_SAMPLER(Spell,MugiMistSpells)
float4 row(int i){return tex2Dfetch(MR,int2(i,0));}
float4 origin(){
 // Same draw as viewRay and the private depth. A D3D11 Load outside the
 // legacy 7-texel snapshot returns zero, so older add-ons keep the bridge fallback.
 float4 eye=row(7);if(eye.w==1 && all(abs(eye.xyz)<1e6))return eye;
 return MugiLW::Origin.w>0?MugiLW::Origin:MugiLW::SceneCamera;
}
float4 meta(){return float4(floor(Feet.xz*2),MugiLW::Zone,Feet.w);}
// R: transported wake deficit; GB: horizontal velocity (m/s). Coordinates are
// absolute half-metre cells. Clip every history tap BEFORE indexing the ring.
bool inWindow(int2 i,int2 ctr){int2 d=i-ctr;return all(d>=-64)&&all(d<64);}
float3 priorFlow(int2 i,int2 ctr){return inWindow(i,ctr)?tex2Dfetch(WOld,i&127).rgb:0.;}
float spin(int2 i,int2 ctr){int2 ex=int2(1,0),ey=int2(0,1);
 return priorFlow(i+ex,ctr).z-priorFlow(i-ex,ctr).z-priorFlow(i+ey,ctr).y+priorFlow(i-ey,ctr).y;}
int2 fluidCell(float2 slot){int2 corner=int2(meta().xy)-64;return corner+((int2(slot)-corner)&127);}
float4 WakeStep(float4 p:SV_Position):SV_Target{
 float4 m=meta(),old=tex2Dfetch(WMeta,int2(0,0));if(m.w==0||MistWakeSeconds<=0)return 0;
 int2 cell=fluidCell(p.xy),ctr=int2(old.xy);float2 x=(float2(cell)+.5)*.5;
 float dt=clamp(dtMs*.001,0.,.25);float3 state=0.;
 if(!MugiMistReset && old.w>0 && old.z==m.z && all(abs(m.xy-old.xy)<16) && inWindow(cell,ctr)){
  state=priorFlow(cell,ctr);
  if(MistFluidStrength>0){
   float2 src=float2(cell)-2.*dt*state.yz;int2 i=int2(floor(src));float2 f=frac(src);
   state=lerp(lerp(priorFlow(i,ctr),priorFlow(i+int2(1,0),ctr),f.x),lerp(priorFlow(i+int2(0,1),ctr),priorFlow(i+1,ctr),f.x),f.y);
   state.yz*=exp(-.8*dt);
   if(MistFluidCurl>0){int2 ex=int2(1,0),ey=int2(0,1);float2 grad=float2(abs(spin(cell+ex,ctr))-abs(spin(cell-ex,ctr)),abs(spin(cell+ey,ctr))-abs(spin(cell-ey,ctr)));
    state.yz+=float2(grad.y,-grad.x)/max(length(grad),.0001)*spin(cell,ctr)*MistFluidCurl*dt*1.5;}
  }else state.yz=0;
  state.x=max(0.,state.x-dt/max(.01,MistWakeSeconds));
 }
 for(int j=0;j<int(min(Movers,10u));j++){float2 vel=Velocity[j];float speed=length(vel);if(speed<.15 || speed>20 || abs(Disc[j].y-Feet.y)>2)continue;
  float2 step=vel*dt,rel=x-Disc[j].xz;rel+=step*saturate(-dot(rel,step)/max(.0001,dot(step,step)));float d=length(rel),r=clamp(Disc[j].w,.35,2)+.28;
  state.x=max(state.x,(1-smoothstep(.1,r,d))*saturate(speed*1.3));
  if(MistFluidStrength>0){float k=(1.-exp(-12.*dt))*(1.-smoothstep(.1,1.8*r,d));
   state.yz=lerp(state.yz,MistFluidStrength*(vel+.55*speed*rel/max(.25,d)),k);}
 }
 // Alpha stores last frame's local source intensity (not advected). An emitter
 // that persists for 20 frames produces one onset, not 20 fresh explosions.
 float field=0.;float2 force=0.;
 if(MistSpellPush>0 && MistFluidStrength>0 && all(tex2Dsize(Spell)==int2(16,2))){
  float S=clamp(MistSpellPush,0.,40.),growth=1.+.35*log2(max(4.,S)*.25);float2 acc=0;
  for(int k=0;k<8;k++){float4 e=tex2Dfetch(Spell,int2(k,0));float2 metaE=tex2Dfetch(Spell,int2(k,1)).xy;if(!(e.w>0 && metaE.x>0))continue;
   float2 d=x-e.xz;float rr=e.w*growth,weight=exp(-dot(d,d)/(rr*rr))*metaE.x*saturate((4.-abs(e.y-Feet.y))*.5);
   if(weight<.01)continue;float2 dir=d/max(.001,length(d));int2 tile=int2(floor(e.xz*.25));uint signKey=(uint(tile.x)*73856093u)^(uint(tile.y)*19349663u);
   float swirl=(signKey&128u)?-2.:2.;float burst=6.*saturate(1.-metaE.y/(.25*growth));
   acc+=weight*(3.*(1.+burst)*dir+swirl*float2(-dir.y,dir.x));field+=weight;
  }
  state.yz+=dt*clamp(S*acc,-60.*max(1.,S*.25),60.*max(1.,S*.25));
  if(MistSpellHeat)state.x=saturate(state.x+1.5*dt*min(field,2.)*(S<=4.?S:2.*sqrt(S)));
 }else if(MistSpellPush>0 && MistFluidStrength>0 && all(tex2Dsize(Spell)==int2(16,1))){
  for(int k=0;k<16;k++){float4 e=tex2Dfetch(Spell,int2(k,0));if(!(e.w>=.5 && e.w<=4))continue;
   float r=1.25+e.w,vertical=1.-smoothstep(.5,r,abs(e.y-Feet.y));float2 d=x-e.xz;float dist=length(d);
   float weight=(1.-smoothstep(.15,r,dist))*vertical;
   float2 dir=d/max(.25,dist);int2 key=int2(floor(e.xz*.25));float handed=((key.x^key.y)&1)?1.:-1.;
   field=max(field,weight);force+=weight*(dir+.65*handed*float2(-dir.y,dir.x));
  }
  float previous=0.;if(!MugiMistReset && old.w>0 && old.z==m.z && all(abs(m.xy-old.xy)<16) && inWindow(cell,ctr))previous=tex2Dfetch(WOld,cell&127).a;
  float onset=max(0.,field-previous);float gain=sqrt(MistSpellPush);
  state.yz+=force/max(1.,length(force))*gain*(2.5*onset+2.*dt);
  if(MistSpellHeat)state.x=saturate(state.x+dt*field*.8*gain);
 }
 state.yz*=min(1.,6./max(.001,length(state.yz)));return float4(state,field);
}
// Approximate local pressure projection: backward divergence, forward gradient
// on the same half-metre lattice. Zero exterior pressure is an open boundary.
texture MugiMistDiv {Width=128;Height=128;Format=R16F;};texture MugiMistPA {Width=128;Height=128;Format=R16F;};texture MugiMistPB {Width=128;Height=128;Format=R16F;};
POINT_SAMPLER(PDiv,MugiMistDiv) POINT_SAMPLER(PA,MugiMistPA) POINT_SAMPLER(PB,MugiMistPB)
float4 localTap(sampler2D s,int2 i){return inWindow(i,int2(meta().xy))?tex2Dfetch(s,i&127):0.;}
float Divergence(float4 p:SV_Position):SV_Target{if(MistFluidStrength<=0)return 0;int2 i=fluidCell(p.xy);float2 v=tex2Dfetch(WNew,int2(p.xy)).gb;
 return 2.*(v.x-localTap(WNew,i-int2(1,0)).g+v.y-localTap(WNew,i-int2(0,1)).b);}
float PZero(float4 p:SV_Position):SV_Target{return 0.;}
float jacobi(sampler2D src,float2 slot){if(MistFluidStrength<=0)return 0;int2 i=fluidCell(slot);return .25*(localTap(src,i+int2(1,0)).r+localTap(src,i-int2(1,0)).r+localTap(src,i+int2(0,1)).r+localTap(src,i-int2(0,1)).r-.25*tex2Dfetch(PDiv,int2(slot)).r);}
float PressureA(float4 p:SV_Position):SV_Target{return jacobi(PB,p.xy);}
float PressureB(float4 p:SV_Position):SV_Target{return jacobi(PA,p.xy);}
float4 ProjectFlow(float4 p:SV_Position):SV_Target{float4 v=tex2Dfetch(WNew,int2(p.xy));if(MistFluidStrength>0){int2 i=fluidCell(p.xy);float pr=tex2Dfetch(PA,int2(p.xy)).r;
 v.yz-=2.*(float2(localTap(PA,i+int2(1,0)).r,localTap(PA,i+int2(0,1)).r)-pr);}return v;}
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
float nearDeck(float2 pair,float y){return abs(pair.y-y)<abs(pair.x-y)?pair.y:pair.x;}
// x: primary height, y: alternate floor, z: hollow depth, w: support.
float4 GroundSolve(float4 pix:SV_Position):SV_Target{
 int2 I=worldCell(int2(pix.xy));float2 me;if(!pairAt(I,me))return 0;
 float2 sh=0,sw=0;
 for(int j=-2;j<=2;j++)for(int i=-2;i<=2;i++){
  float2 h;if(!pairAt(I+int2(i,j),h))continue;
  // Match both layers by height, not by their slot in the collision pair.
  float2 y=float2(nearDeck(h,me.x),nearDeck(h,me.y));
  float2 k=(3-abs(i))*(3-abs(j))*(1.-smoothstep(1.6,2.5,abs(y-me)));sh+=k*y;sw+=k;
 }
 bool first=sw.x>=12.,second=MugiLW::TerrainState.z==1 && abs(me.y-me.x)>=1.5 && sw.y>=12.;
 if(!first&&!second)return 0;float2 heights=sh/max(sw,.0001);
 float base=first?heights.x:heights.y,other=second?heights.y:base;
 float hollow=0;
 for(int k=0;k<4;k++){int2 dir=k==0?int2(1,0):k==1?int2(0,1):k==2?int2(1,1):int2(-1,1);float2 rim=base;
  for(int t=1;t<=4;t++){float2 h;if(pairAt(I+dir*t,h)){float y=nearDeck(h,base);if(abs(y-base)<2.5)rim.x=max(rim.x,y);}if(pairAt(I-dir*t,h)){float y=nearDeck(h,base);if(abs(y-base)<2.5)rim.y=max(rim.y,y);}}hollow=max(hollow,min(rim.x,rim.y)-base);}
 float4 cur=float4(base,other,min(hollow,1.5*MistHeight),1.);
 float4 prev=tex2Dfetch(Previous,I&31);
 if(retained(I,mapped())&&prev.w>0&&cur.w>0&&abs(prev.x-cur.x)<2.5){cur.xz=lerp(prev.xz,cur.xz,.1);}
 return cur;
}
float4 KeepGround(float4 pix:SV_Position):SV_Target{return tex2Dfetch(Field,int2(pix.xy));}
float4 groundSample(int2 I){int2 r=I-centre();if(any(r < -16)||any(r>=16))return 0;return tex2Dfetch(Field,I&31);}
// Extend only from measured, solved cells, never from last frame's extension.
// One cell is four metres. Let a bank trail off beyond a shore or ledge
// without inventing a permanent floor across open water or joining two decks.
texture MugiMistRim {Width=32;Height=32;Format=RGBA32F;};POINT_SAMPLER(Rim,MugiMistRim)
float4 BankRim(float4 pixel:SV_Position):SV_Target{
 int2 I=worldCell(int2(pixel.xy));float4 cell=groundSample(I);float2 realFloor;
 if(cell.w>0 || !mapped() || pairAt(I,realFloor))return cell;
 float nearest=17.;float4 source=0;
 for(int j=-3;j<=3;j++)for(int i=-3;i<=3;i++){float ds=i*i+j*j;
  if(ds>=nearest || ds>=16)continue;float4 candidate=groundSample(I+int2(i,j));
  if(candidate.w>0){nearest=ds;source=candidate;}}
 source.w*=1.-smoothstep(0.,4.,sqrt(nearest));return source;
}
float4 rimSample(int2 I){int2 r=I-centre();if(any(r < -16)||any(r>=16))return 0;return tex2Dfetch(Rim,I&31);}
float4 supported(float4 t,float2 anchor,float w){float2 h=float2(nearDeck(t.xy,anchor.x),nearDeck(t.xy,anchor.y));
 float2 k=w*t.w*(1.-smoothstep(1.6,2.5,abs(h-anchor)));return float4(h*k,k);}
float4 floorsAt(float2 xz,out float hollow){float2 q=xz/4.-.5,f=frac(q);int2 I=int2(floor(q));
 float4 a=rimSample(I),b=rimSample(I+int2(1,0)),c=rimSample(I+int2(0,1)),d=rimSample(I+1);
 float4 ref=f.x<.5?(f.y<.5?a:c):(f.y<.5?b:d);hollow=lerp(lerp(a.z,b.z,f.x),lerp(c.z,d.z,f.x),f.y);
 float4 v=supported(a,ref.xy,(1-f.x)*(1-f.y))+supported(b,ref.xy,f.x*(1-f.y))+supported(c,ref.xy,(1-f.x)*f.y)+supported(d,ref.xy,f.x*f.y);
 float2 h=v.xy/max(v.zw,.0001);v.zw=saturate(v.zw);
 if(abs(ref.y-ref.x)<1.5)v.w=0;return float4(h,v.zw);
}
// Exact vertical integral of a constant layer followed by an exponential tail.
// Endpoints on the opaque surface clip this integral, not a sample centre.
float primitive(float y,float top,float H){return min(y,top)+H*(1.-exp(-max(y-top,0.)/H));}
float bank(float y,float dy,float floorY,float level,float H){float a=clamp(y-floorY,0.,level+6.*H),b=clamp(y+dy-floorY,0.,level+6.*H);
 if(abs(dy)<.001){float h=y+.5*dy-floorY;return h>=0&&h<level+6.*H?exp(-max(h-level,0.)/H):0;}
 return (primitive(b,level,H)-primitive(a,level,H))/dy;
}
float strand(float3 eye,float3 ray,float t,float ds,float y,float dy,float wFloor,float level,float H,float nl,float2 bendDrift,float2 along,float2 across){
 float scale=max(.6,MistWispScale);
     // The integral can hit a thin deck even when the interval midpoint is in
     // clear air. Sample the occupied part, not the camera-distance shell.
     float wa=0.,wb=1.;if(abs(dy)>.0001){float2 cut=(wFloor+float2(0.,level+6.*H)-y)/dy;
      wa=saturate(min(cut.x,cut.y));wb=saturate(max(cut.x,cut.y));}
     float3 at=eye+ray*(t+.5*(wa+wb)*ds);
     float2 wpos=at.xz+bendDrift;
     float2 w=float2(dot(wpos,along)*.35,dot(wpos,across))/scale;
     w.y+=1.7*(nl-.5); // bend the strands with the larger bank
     // Average along the ray interval to avoid stippling as the camera passes a cell edge.
     float2 halfTap=.25*(wb-wa)*ds*float2(dot(ray.xz,along)*.35,dot(ray.xz,across))/scale;
     float n=.5*(noise(w-halfTap)+noise(w+halfTap));
 return lerp(1.,2.*smoothstep(.30,.70,n),MistWispStrength);
}
texture MugiMistAir { Width=(BUFFER_WIDTH+1)/2;Height=(BUFFER_HEIGHT+1)/2;Format=RG32F;};POINT_SAMPLER(MAir,MugiMistAir)
float2 integrateDepth(int2 px,float z){
 float4 o=origin();if(MugiLW::Environment.y!=0||o.w<=0||MistDensity<=0||dot(row(0).xyz,row(0).xyz)<.9)return 0;
 if(!(z>=0&&z<=1))return 0;
 float3 ray=viewRay(px,z==0?.5:z);float dist=length(ray);if(!(dist>1e-5))return 0;ray/=dist;
 float2 breeze=MugiLW::FogWind.z==1?clamp(MugiLW::FogWind.xy,-5,5):float2(.8,.32);
 float2 drift=breeze*(-float(clockMs)*.000625*MistDrift); // metres; varying scale must not change wind speed
 float2 along=length(breeze)>.01?normalize(breeze):float2(1,0),across=float2(-along.y,along.x);
 bool wisps=MistWispStrength>0;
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
   if(h.z+h.w>0){float3 fluid=0;float2 rel=abs(p.xz-Feet.xz);float away=max(rel.x,rel.y);
    if(Feet.w>0 && away<31 && abs(p.y-Feet.y)<3)fluid=tex2Dlod(WakeLinear,float4(p.xz/64.,0,0)).rgb*(1.-smoothstep(28.,31.,away));
    float2 bend=fluid.yz*(-.65*MistBankFlow);float2 q=(p.xz+bend+drift)/max(0.1,MistBankScale);float nl=.65*noise(q)+.35*noise(2.03*q+float2(19.1,3.9));
    float sampleY=clamp(p.y,h.x,h.x+6.*H);float roll=(3.*(nl-.5)+1.5*(noise(2.6*q+float2(5.7,31.3)+sampleY*.12)-.5))*H;
    float level=max(0.,.1+roll),y=o.y+t*ray.y,dy=ds*ray.y;
    float m=h.z*bank(y,dy,h.x,level,H);if(hollow>0)m=max(m,h.z*saturate(hollow/H)*bank(y,dy,h.x,hollow,H));
    // Each contribution already carries its matched floor's support and integrated bank density.
    // Apply detail to that contribution, not to an independently chosen wisp floor.
    if(wisps && m>0)m*=strand(o.xyz,ray,t,ds,y,dy,h.x,max(level,hollow),H,nl,bend+drift*.85,along,across);
    if(h.w>0){float other=h.w*bank(y,dy,h.y,level,H);
     if(wisps && other>0)other*=strand(o.xyz,ray,t,ds,y,dy,h.y,level,H,nl,bend+drift*.85,along,across);
     m=max(m,other);}
    m*=1.-.93*saturate(fluid.x);
    total+=ds*m*(.35+1.3*saturate((nl-.25)*2.))*smoothstep(0.,12.,min(min(p.x-corner.x,corner.x+120.-p.x),min(p.z-corner.y,corner.y+120.-p.z)));
   }}
  edge+=float2(edge.x<=end?period.x:0.,edge.y<=end?period.y:0.);t=end;
 }
 return float2(min(.86,1-exp(-total*.53*MistDensity)),z);
}
float2 integratePixel(int2 px){return integrateDepth(px,tex2Dfetch(MZ,px).r);}
uniform int MugiDisplayInput <source="mugi_display_input";>;
float3 decodeDisplay(float3 v){return lerp(v/12.92,pow((v+.055)/1.055,2.4),step(.04045,v));}
float3 encodeDisplay(float3 v){return lerp(v*12.92,1.055*pow(v,1./2.4)-.055,step(.0031308,v));}
float3 haze(float3 c,float o){
 // The game HDR target is linear. The final UNORM scene is display encoded;
 // ReShade's BackBuffer sampler and this pass do not request hardware sRGB.
 float3 sceneRGB=MugiDisplayInput!=0?decodeDisplay(saturate(c)):c;
 float3 fogged=lerp(sceneRGB,max(sceneRGB,float3(.52,.58,.61)),o);
 return MugiDisplayInput!=0?encodeDisplay(fogged):fogged;
}
float2 Integrate(float4 pix:SV_Position,float2 uv:TEXCOORD):SV_Target{return integratePixel(min(int2(uv*float2(BUFFER_WIDTH,BUFFER_HEIGHT)),int2(BUFFER_WIDTH-1,BUFFER_HEIGHT-1)));}
float4 DrawMist(float4 pix:SV_Position,float2 uv:TEXCOORD):SV_Target{
 float z=tex2Dfetch(MZ,int2(pix.xy)).r;float2 at=uv*float2((BUFFER_WIDTH+1)/2,(BUFFER_HEIGHT+1)/2)-.5;int2 base=int2(floor(at));float2 f=frac(at);float opacity=0,weights=0,edgeOpacity=0,rejected=0;
 [unroll]for(int k=0;k<4;k++){int2 d=int2(k&1,k>>1);float2 tap=tex2Dfetch(MAir,clamp(base+d,0,int2((BUFFER_WIDTH-1)/2,(BUFFER_HEIGHT-1)/2))).rg;float2 b=lerp(1-f,f,float2(d));float weight=b.x*b.y*saturate(1-abs(tap.y-z)/max(.000001,z*.035));opacity+=weight*tap.x;weights+=weight;float other=b.x*b.y-weight;edgeOpacity+=other*tap.x;rejected+=other;}
 // At silhouettes the low-res footprint may not contain the correct surface.
 if(weights<.12)opacity=integratePixel(int2(pix.xy)).x;else opacity/=weights;
 // At a depth break, a single depth sample does not describe the already
 // antialiased pixel. Share only the local half-res footprint, not distant fog.
 if(rejected>.001)opacity=lerp(opacity,edgeOpacity/rejected,min(.5,rejected));
 int2 px=int2(pix.xy);float4 src=tex2Dfetch(ReShade::BackBuffer,px);
 if(!(opacity>.0005))discard;return float4(haze(src.rgb,opacity),1);
}
technique Mugi_Ground_Mist <ui_label="Mugi Ground Mist";ui_tooltip="Outdoor ground mist at night or during rain, snow or fog.";>{
 pass{VertexShader=PostProcessVS;PixelShader=WakeStep;RenderTarget=MugiMistWake;}
 pass{VertexShader=PostProcessVS;PixelShader=Divergence;RenderTarget=MugiMistDiv;}
 pass{VertexShader=PostProcessVS;PixelShader=PZero;RenderTarget=MugiMistPB;}
 pass{VertexShader=PostProcessVS;PixelShader=PressureA;RenderTarget=MugiMistPA;}
 pass{VertexShader=PostProcessVS;PixelShader=PressureB;RenderTarget=MugiMistPB;}
 pass{VertexShader=PostProcessVS;PixelShader=PressureA;RenderTarget=MugiMistPA;}
 pass{VertexShader=PostProcessVS;PixelShader=PressureB;RenderTarget=MugiMistPB;}
 pass{VertexShader=PostProcessVS;PixelShader=PressureA;RenderTarget=MugiMistPA;}
 pass{VertexShader=PostProcessVS;PixelShader=ProjectFlow;RenderTarget=MugiMistOld;}
 pass{VertexShader=PostProcessVS;PixelShader=Remember;RenderTarget=MugiMistMeta;}
 pass{ComputeShader=ClearFloor<8,8>;DispatchSizeX=4;DispatchSizeY=4;}
 pass{ComputeShader=ObserveFloor<8,8>;DispatchSizeX=(BUFFER_WIDTH+31)/32;DispatchSizeY=(BUFFER_HEIGHT+31)/32;}
 pass{VertexShader=PostProcessVS;PixelShader=GroundSolve;RenderTarget=MugiMistField;}
 pass{VertexShader=PostProcessVS;PixelShader=BankRim;RenderTarget=MugiMistRim;}
 pass{VertexShader=PostProcessVS;PixelShader=KeepGround;RenderTarget=MugiMistHistory;}
 pass{VertexShader=PostProcessVS;PixelShader=GroundKey;RenderTarget=MugiGroundKeys;}
 pass{VertexShader=PostProcessVS;PixelShader=Integrate;RenderTarget=MugiMistAir;}
 pass{VertexShader=PostProcessVS;PixelShader=DrawMist;ColorWriteMask=7;}
}
