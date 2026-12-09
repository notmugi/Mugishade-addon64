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
 h=tex2Dfetch(TerrainPoint,cell&255).rg;
 // Kind 0 is a single plate's [min,max] envelope, not two walkable decks.
 // Kind 1 duplicates a single hit; a measured pair can arrive in either order.
 if(!all(abs(h)<1e6) || (h.y<h.x && !(TerrainState.z==1 && h.x-h.y>=1.5)))return false;
 if(TerrainState.z==0 || abs(h.y-h.x)<1.5)h=h.xx;
 else h=float2(min(h.x,h.y),max(h.x,h.y));
 return true;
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
   state.yz*=exp(-lerp(.8,.42,MistFluidCurl)*dt);
   if(MistFluidCurl>0){int2 ex=int2(1,0),ey=int2(0,1);float2 grad=float2(abs(spin(cell+ex,ctr))-abs(spin(cell-ex,ctr)),abs(spin(cell+ey,ctr))-abs(spin(cell-ey,ctr)));
    state.yz+=float2(grad.y,-grad.x)/max(length(grad),.0001)*spin(cell,ctr)*MistFluidCurl*dt*1.5;}
  }else state.yz=0;
  state.x=max(0.,state.x-dt/max(.01,MistWakeSeconds));
 }
 for(int j=0;j<int(min(Movers,10u));j++){float2 vel=Velocity[j];float speed=length(vel);if(speed<.15 || speed>20 || abs(Disc[j].y-Feet.y)>2)continue;
  float2 step=vel*dt,rel=x-Disc[j].xz;rel+=step*saturate(-dot(rel,step)/max(.0001,dot(step,step)));float d=length(rel),r=clamp(Disc[j].w,.35,2)+.28;
  // Retain some visible tracer inside the wake rather than erasing the whole trail.
  state.x=max(state.x,(1-smoothstep(.1,r,d))*saturate(speed*1.3)*(MistFluidStrength>0?.68:1.));
  if(MistFluidStrength>0){// Entraining a compact disc creates two opposite shear layers. Pressure
   // projection turns that shear around the flanks; a broad radial kick hides it.
   float k=(1.-exp(-19.*dt))*(1.-smoothstep(max(0.,r-.38),r+.38,d));
   state.yz=lerp(state.yz,MistFluidStrength*vel,k);}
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
// Transport the visible bank coordinates with the *projected* velocity. Bending
// by instantaneous velocity alone makes the pattern snap back as the flow slows.
// R=clearing; GB=backward material displacement (metres). Single lookup in march.
texture MugiMistWarp {Width=128;Height=128;Format=RGBA16F;};
texture MugiMistWarpOld {Width=128;Height=128;Format=RGBA16F;};
sampler WarpRead {Texture=MugiMistWarpOld;MinFilter=LINEAR;MagFilter=LINEAR;AddressU=WRAP;AddressV=WRAP;};
POINT_SAMPLER(WarpTemp,MugiMistWarp)
float4 TransportPattern(float4 p:SV_Position):SV_Target{
 int2 cell=fluidCell(p.xy);float3 flow=tex2Dfetch(WOld,int2(p.xy)).rgb;
 float4 now=meta(),old=tex2Dfetch(WMeta,int2(0,0));float dt=clamp(dtMs*.001,0.,.12);
 float2 step=flow.yz*dt,src=float2(cell)-step*2.,offset=0;int2 base=int2(floor(src)),ctr=int2(old.xy);
 if(MistFluidStrength>0 && MistWakeSeconds>0 && now.w>0 && !MugiMistReset && old.w>0 && old.z==now.z && all(abs(now.xy-old.xy)<16) && inWindow(base,ctr) && inWindow(base+1,ctr)){
  offset=tex2Dlod(WarpRead,float4((src+.5)/128.,0,0)).gb*exp(-dt/max(.5,min(MistWakeSeconds,6.)))-step;
  offset*=min(1.,2.5/max(.001,length(offset)));
 }
 return float4(flow.x,offset,0);
}
float4 SavePattern(float4 p:SV_Position):SV_Target{return tex2Dfetch(WarpTemp,int2(p.xy));}
float4 Remember(float4 p:SV_Position):SV_Target{return meta();}
float hash(float2 p){float3 q=frac(p.xyx*float3(.1031,.11369,.13787));q+=dot(q,q.yxz+19.19);return frac((q.x+q.y)*q.z);}
// Compact gradient kernels, not bilinear interpolation of axis-aligned hash blocks.
float kernel(float2 offset,float seed){float2 g=frac(float2(seed,seed*47.17+.31))*2.-1.;float k=max(.5-dot(offset,offset),0.);return k*k*k*k*dot(offset,g*rsqrt(max(dot(g,g),.0001)));}
float noise(float2 p){float2 i=floor(p+(p.x+p.y)*.366025404),x=p-i+(i.x+i.y)*.211324865;
 float2 axis=x.x>x.y?float2(1,0):float2(0,1);return saturate(.5+35.*(kernel(x,hash(i))+kernel(x-axis+.211324865,hash(i+axis))+kernel(x-.577350269,hash(i+1.))));}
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
texture MugiMistField {Width=32;Height=32;Format=RGBA32F;};
POINT_SAMPLER(Field,MugiMistField)
// The bridge already votes across collision rays. Do not discard an isolated
// measured cell, smooth a thin deck into its lower floor, or retain a vanished hit.
// Field: sorted heights, lower-floor hollow, measured flag. A singleton repeats x.
float4 GroundSolve(float4 pix:SV_Position):SV_Target{
 int2 I=worldCell(int2(pix.xy));float2 h;if(!pairAt(I,h))return 0;
 float hollow=0;
 for(int k=0;k<4;k++){int2 dir=k==0?int2(1,0):k==1?int2(0,1):k==2?int2(1,1):int2(-1,1);float2 rim=h.x;
  for(int t=1;t<=4;t++){float2 n;if(pairAt(I+dir*t,n) && abs(n.x-h.x)<2.5)rim.x=max(rim.x,n.x);
   if(pairAt(I-dir*t,n) && abs(n.x-h.x)<2.5)rim.y=max(rim.y,n.x);}
  hollow=max(hollow,min(rim.x,rim.y)-h.x);
 }
 // B is zero for bridges without roof evidence. Store 1+packed votes; zero remains the missing-cell flag.
 float votes=mapped()?tex2Dfetch(MugiLW::TerrainPoint,I&255).b:0.;
 return float4(h,min(hollow,1.5*MistHeight),1.+votes);
}
float4 groundSample(int2 I){int2 r=I-centre();if(any(r < -16)||any(r>=16))return 0;return tex2Dfetch(Field,I&31);}
// Reconstruct relative to a measured floor, never by rank (a neighbour's
// "lower" hit may actually be this cell's upper deck). One vote per column.
float matchedHeight(float anchor,float4 low,float4 high,float4 w){
 float4 dl=low-anchor,dh=high-anchor;
 float4 d=lerp(dl,dh,step(abs(dh),abs(dl)));
 float4 v=w*(1.-smoothstep(.75,1.5,abs(d)));
 return anchor+dot(d,v)/max(.000001,dot(v,1.));
}
// Exact vertical integral of a constant layer followed by an exponential tail.
// Endpoints on the opaque surface clip this integral, not a sample centre.
float primitive(float y,float top,float H){return min(y,top)+H*(1.-exp(-max(y-top,0.)/H));}
float bank(float y,float dy,float floorY,float level,float H){float a=clamp(y-floorY,0.,level+6.*H),b=clamp(y+dy-floorY,0.,level+6.*H);
 if(abs(dy)<.001){float h=y+.5*dy-floorY;return h>=0&&h<level+6.*H?exp(-max(h-level,0.)/H):0;}
 return (primitive(b,level,H)-primitive(a,level,H))/dy;
}
// Wisp shape is a world-space material, not a filter oriented along the eye ray.
// Evaluate bend, bank modulation and detail at the SAME occupied point. At a
// steep viewing angle the interval centre can be well above the actual layer.
float strand(float2 at,float2 drift,float2 along,float2 across,bool onPlayerFloor){
 float2 bend=0.;float away=max(abs(at.x-Feet.x),abs(at.y-Feet.z));
 if(onPlayerFloor && Feet.w>0 && away<31.)bend=tex2Dlod(WarpRead,float4(at/64.,0,0)).gb*(MistBankFlow*(1.-smoothstep(28.,31.,away)));
 float2 q=(at+bend+drift)/max(.1,MistBankScale);
 float nl=.65*noise(q)+.35*noise(2.03*q+float2(19.1,3.9));
 float2 pos=at+bend+drift*.85;
 float2 w=float2(dot(pos,along)*.35,dot(pos,across))/max(.6,MistWispScale);w.y+=1.7*(nl-.5);
 return lerp(1.,2.*smoothstep(.30,.70,noise(w)),MistWispStrength);
}
float2 occupiedXZ(float2 start,float2 delta,float y,float dy,float floorY,float top){
 float f=.5;if(abs(dy)>.0001){float2 ends=saturate((floorY+float2(0.,top)-y)/dy);f=.5*(ends.x+ends.y);}return start+f*delta;
}
// Current-frame directionalshadow draws: game view -> shadow atlas. Missing or
// unsupported cascades are neutral. This evaluates one representative fog depth,
// not the surface behind the fog, and never traces additional rays.
uniform float MistSunShadow < ui_label="Sun shadow on mist"; ui_type="slider"; ui_min=0.; ui_max=1.; ui_step=.01; > = .55;
uniform int MugiSunCount <source="mugi_mist_sun_count";>;
texture2D MugiSunDepth:MUGI_MIST_SUN_DEPTH;texture2D MugiSunRows:MUGI_MIST_SUN_ROWS;
POINT_SAMPLER(SunDepth,MugiSunDepth) POINT_SAMPLER(SunRows,MugiSunRows)
float shadowAt(float3 pos){
 float4 wp=float4(pos,1.);float best=0.,depthSign=1.;float3 chosen=0.;
 [loop]for(int i=0;i<min(MugiSunCount,8);++i){float4 span=tex2Dfetch(SunRows,int2(6,i));
  float vz=dot(wp,tex2Dfetch(SunRows,int2(9,i)));float weight=saturate(min(-vz-span.x,span.y+vz)*span.z);if(!(weight>best))continue;
  float4 vp=float4(dot(wp,tex2Dfetch(SunRows,int2(7,i))),dot(wp,tex2Dfetch(SunRows,int2(8,i))),vz,1.);
  float4 q=float4(dot(vp,tex2Dfetch(SunRows,int2(0,i))),dot(vp,tex2Dfetch(SunRows,int2(1,i))),dot(vp,tex2Dfetch(SunRows,int2(2,i))),dot(vp,tex2Dfetch(SunRows,int2(3,i))));
  if(!(q.w>.00001))continue;float3 coord=q.xyz/q.w;if(!all(coord>0. && coord<1.))continue;chosen=coord;depthSign=tex2Dfetch(SunRows,int2(5,i)).w;best=weight;if(best>=1.)break;
 }
 if(best<=0.)return 0.;float z=tex2Dlod(SunDepth,float4(chosen.xy,0,0)).r;return (chosen.z-z)*depthSign>.0003?best:0.;
}
texture MugiMistAir { Width=(BUFFER_WIDTH+1)/2;Height=(BUFFER_HEIGHT+1)/2;Format=RGBA16F;};POINT_SAMPLER(MAir,MugiMistAir)
float2 integrateFamily(float2 axis,float4 o,float3 ray,float reach,float H,float2 corner,float2 drift,float2 along,float2 across,bool wisps){
 float dir=dot(ray.xz,axis);if(dir<0.)axis=-axis;
 float stride=.60/max(.000001,abs(dir));float next=(1.-frac(dot(o.xz,axis)/.60))*stride;
 float t=0,weightedT=0,total=0;
 [loop]for(int i=0;i<150&&t<reach;i++){
  float end=min(reach,next),ds=end-t;next+=stride;float3 p=o.xyz+ray*((t+end)*.5);
  if(ds>.00001){float2 grid=p.xz*.25-.5,f=frac(grid);int2 I=int2(floor(grid));
   float4 g0=groundSample(I),g1=groundSample(I+int2(1,0)),g2=groundSample(I+int2(0,1)),g3=groundSample(I+1);
   float4 lo=float4(g0.x,g1.x,g2.x,g3.x),hi=float4(g0.y,g1.y,g2.y,g3.y),dep=float4(g0.z,g1.z,g2.z,g3.z);
   float4 flags=float4(g0.w,g1.w,g2.w,g3.w), roofBits=max(flags-1.,0.);
   float4 highVotes=floor(roofBits/16.), lowVotes=roofBits-16.*highVotes;
   float4 w=float4((1.-f.x)*(1.-f.y),f.x*(1.-f.y),(1.-f.x)*f.y,f.x*f.y)*saturate(flags);
   float cover=dot(w,1.);if(cover>.5){float3 fluid=0;float away=max(abs(p.x-Feet.x),abs(p.z-Feet.z));
    float4 nearFeet=1.-step(3.,min(abs(lo-Feet.y),abs(hi-Feet.y)));
    if(Feet.w>0 && away<31 && dot(w,nearFeet)>0)fluid=tex2Dlod(WarpRead,float4(p.xz/64.,0,0)).rgb*(1.-smoothstep(28.,31.,away));
    float2 bend=fluid.yz*MistBankFlow,q=(p.xz+bend+drift)/max(.1,MistBankScale);
    float nl=.65*noise(q)+.35*noise(2.03*q+float2(19.1,3.9));float y=o.y+t*ray.y,dy=ds*ray.y;
    float4 todoLo=w*saturate(1.-.2*lowVotes),todoHi=w*saturate(1.-.2*highVotes)*step(.0001,abs(hi-lo));float m=0.;
    // Equal-height anchors share one evaluation (normally just one on a flat
    // floor, two on a pair of flat decks). Unsupported columns have zero weight.
    [loop]for(int k=0;k<8;k++){int j=k&3;float remaining=k<4?todoLo[j]:todoHi[j];if(remaining<=0.)continue;
     float a=k<4?lo[j]:hi[j];float4 wl=todoLo*(1.-step(.0001,abs(lo-a))),wh=todoHi*(1.-step(.0001,abs(hi-a)));
     todoLo-=wl;todoHi-=wh;float weight=dot(wl+wh,1.),fl=matchedHeight(a,lo,hi,w);
     float hollow=dot(wl,dep)/max(weight,1e-8);float sampleY=clamp(p.y,fl,fl+6.*H);
     float level=max(0.,.1+(3.*(nl-.5)+1.5*(noise(2.6*q+float2(5.7,31.3)+sampleY*.12)-.5))*H);
     float density=bank(y,dy,fl,level,H);if(hollow>0)density=max(density,saturate(hollow/H)*bank(y,dy,fl,hollow,H));
     if(wisps && density>0)density*=strand(occupiedXZ(o.xz+ray.xz*t,ray.xz*ds,y,dy,fl,max(level,hollow)+6.*H),drift,along,across,abs(fl-Feet.y)<3.);
     m+=weight*density;if(!any(todoLo>0.) && !any(todoHi>0.))break;
    }
    float contribution=ds*m*smoothstep(.5,1.,cover)*(1.-.93*saturate(fluid.x))*(.35+1.3*saturate((nl-.25)*2.))*smoothstep(0.,12.,min(min(p.x-corner.x,corner.x+120.-p.x),min(p.z-corner.y,corner.y+120.-p.z)));
    total+=contribution;weightedT+=contribution*((t+end)*.5);
   }}
  t=end;
 }
 return float2(total,weightedT);
}
float3 integrateDepth(int2 px,float z){
 float4 o=origin();if(MugiLW::Environment.y!=0||o.w<=0||MistDensity<=0||dot(row(0).xyz,row(0).xyz)<.9)return 0;
 if(!(z>=0&&z<=1))return 0;
 float3 ray=viewRay(px,z==0?.5:z);float dist=length(ray);if(!(dist>1e-5))return 0;ray/=dist;
 float2 breeze=MugiLW::FogWind.z==1?clamp(MugiLW::FogWind.xy,-5,5):float2(.8,.32);
 float2 drift=breeze*(-float(clockMs)*.000625*MistDrift); // metres; varying scale must not change wind speed
 float2 along=length(breeze)>.01?normalize(breeze):float2(1,0),across=float2(-along.y,along.x);
 bool wisps=MistWispStrength>0;
 // Keep a bounded horizontal sampling footprint without snapping the sampling
 // intervals to metre-wide X/Z planes. The analytic vertical integral handles steep rays.
 float reach=z==0?1e5:dist,H=max(.04,MistHeight/3.);
 // The moving window fades continuously inside its shortest fully populated side.
 float2 corner=o.xz-60.;
 float2 border=float2(ray.x>=0?corner.x+120.:corner.x,ray.z>=0?corner.y+120.:corner.y);
 if(abs(ray.x)>1e-6)reach=min(reach,(border.x-o.x)/ray.x);if(abs(ray.z)>1e-6)reach=min(reach,(border.y-o.z)/ray.z);
 // Keep the original three plane families; blend the two integrals, NOT
 // their phases or coordinates. Equal weights at a tie regardless of order.
 float2 a=float2(1,0),b=float2(.5,.8660254),c=float2(-.5,.8660254);
 float sa=abs(dot(ray.xz,a)),sb=abs(dot(ray.xz,b)),sc=abs(dot(ray.xz,c));
 if(sb>sa){float2 v=a;a=b;b=v;float h=sa;sa=sb;sb=h;}
 if(sc>sa){b=a;sb=sa;a=c;sa=sc;}else if(sc>sb){b=c;sb=sc;}
 float gap=(sa-sb)/max(length(ray.xz),1e-8);
 float2 acc=integrateFamily(a,o,ray,reach,H,corner,drift,along,across,wisps);
 [branch]if(gap<.05 && length(ray.xz)>1e-7){
  float blend=.5*(1.-smoothstep(0.,.05,gap));
  acc=lerp(acc,integrateFamily(b,o,ray,reach,H,corner,drift,along,across,wisps),blend);
 }
 float total=acc.x,weightedT=acc.y;
 float shade=0.;if(total>.0001 && MistSunShadow>0 && MugiSunCount>0)shade=shadowAt(o.xyz+ray*(weightedT/total));
 return float3(min(.86,1-exp(-total*.53*MistDensity)),z,shade);
}
float3 integratePixel(int2 px){return integrateDepth(px,tex2Dfetch(MZ,px).r);}
uniform int MugiDisplayInput <source="mugi_display_input";>;
float3 decodeDisplay(float3 v){return lerp(v/12.92,pow((v+.055)/1.055,2.4),step(.04045,v));}
float3 encodeDisplay(float3 v){return lerp(v*12.92,1.055*pow(v,1./2.4)-.055,step(.0031308,v));}
uniform float MistEnvironmentTint <ui_label="Environment tint"; ui_type="slider"; ui_min=0.; ui_max=1.; ui_step=.01;> = .55;
uniform float4 MistDirectHue <source="mugi_lw_fog_direct_hue";>;
uniform float4 MistFillHue <source="mugi_lw_fog_fill_hue";>;
float3 haze(float3 c,float o,float shade){
 // The game HDR target is linear. The final UNORM scene is display encoded;
 // ReShade's BackBuffer sampler and this pass do not request hardware sRGB.
 float3 sceneRGB=MugiDisplayInput!=0?decodeDisplay(saturate(c)):c;
 float3 base=float3(.52,.58,.61);float occ=MistSunShadow*saturate(shade);
 float lum=dot(base,float3(.2126,.7152,.0722));
 float3 ambient=lerp(base,lum*MistFillHue.rgb,MistEnvironmentTint*MistFillHue.w);
 float3 direct=lerp(base,lum*MistDirectHue.rgb,MistEnvironmentTint*MistDirectHue.w);
 // Same light budget as before: 15% fill + up to 85% visible directional light.
 float3 fogged=lerp(sceneRGB,max(sceneRGB,.15*ambient+.85*(1.-occ)*direct),o);
 return MugiDisplayInput!=0?encodeDisplay(fogged):fogged;
}
float3 Integrate(float4 pix:SV_Position,float2 uv:TEXCOORD):SV_Target{return integratePixel(min(int2(uv*float2(BUFFER_WIDTH,BUFFER_HEIGHT)),int2(BUFFER_WIDTH-1,BUFFER_HEIGHT-1)));}
float4 DrawMist(float4 pix:SV_Position,float2 uv:TEXCOORD):SV_Target{
 float z=tex2Dfetch(MZ,int2(pix.xy)).r;float2 at=uv*float2((BUFFER_WIDTH+1)/2,(BUFFER_HEIGHT+1)/2)-.5;int2 base=int2(floor(at));float2 f=frac(at);float opacity=0,weights=0,shade=0;
 [unroll]for(int k=0;k<4;k++){int2 d=int2(k&1,k>>1);float3 tap=tex2Dfetch(MAir,clamp(base+d,0,int2((BUFFER_WIDTH-1)/2,(BUFFER_HEIGHT-1)/2))).rgb;float2 b=lerp(1-f,f,float2(d));float weight=b.x*b.y*saturate(1-abs(tap.y-z)/max(.000001,z*.035));opacity+=weight*tap.x;weights+=weight;shade+=weight*tap.x*tap.z;}
 // At silhouettes the low-res footprint may not contain the correct surface.
 if(weights<.12){float3 v=integratePixel(int2(pix.xy));opacity=v.x;shade=v.z;}else{shade/=max(.00001,opacity);opacity/=weights;}
 // Do not add taps rejected by the depth test back into a different surface or clear sky.
 int2 px=int2(pix.xy);float4 src=tex2Dfetch(ReShade::BackBuffer,px);
 if(!(opacity>.0005))discard;return float4(haze(src.rgb,opacity,shade),1);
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
 pass{VertexShader=PostProcessVS;PixelShader=TransportPattern;RenderTarget=MugiMistWarp;}
 pass{VertexShader=PostProcessVS;PixelShader=SavePattern;RenderTarget=MugiMistWarpOld;}
 pass{VertexShader=PostProcessVS;PixelShader=Remember;RenderTarget=MugiMistMeta;}
 pass{ComputeShader=ClearFloor<8,8>;DispatchSizeX=4;DispatchSizeY=4;}
 pass{ComputeShader=ObserveFloor<8,8>;DispatchSizeX=(BUFFER_WIDTH+31)/32;DispatchSizeY=(BUFFER_HEIGHT+31)/32;}
 pass{VertexShader=PostProcessVS;PixelShader=GroundSolve;RenderTarget=MugiMistField;}
 pass{VertexShader=PostProcessVS;PixelShader=GroundKey;RenderTarget=MugiGroundKeys;}
 pass{VertexShader=PostProcessVS;PixelShader=Integrate;RenderTarget=MugiMistAir;}
 pass{VertexShader=PostProcessVS;PixelShader=DrawMist;ColorWriteMask=7;}
}
