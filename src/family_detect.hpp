#pragma once
#include <algorithm>
#include <string>
#include <vector>
#include <string_view>
#include <unordered_map>
namespace family {
enum Phase { post, opaque, launch, consumer, native, blocked, inspectDeferred, atmosphere };
inline bool lower(char c){return c>='a'&&c<='z';} inline bool upper(char c){return c>='A'&&c<='Z';} inline bool digit(char c){return c>='0'&&c<='9';}
inline char fold(char c){return upper(c)?char(c+32):c;}
inline std::string words(std::string_view s){std::string out=" ";for(size_t i=0;i<s.size();++i){char c=s[i];if(!upper(c)&&!lower(c)&&!digit(c)){if(out.back()!=' ')out+=' ';continue;}
    if(i&&((digit(c)&&!digit(s[i-1])&&out.back()!=' ')||(upper(c)&&(lower(s[i-1])||digit(s[i-1])||(upper(s[i-1])&&i+1<s.size()&&lower(s[i+1]))))))out+=' ';out+=fold(c);}out+=' ';return out;}
inline bool has(const std::string &s,std::initializer_list<const char*> tokens){for(auto t:tokens)if(s.find(std::string(" ")+t+" ")!=s.npos)return true;return false;}
// Recognition for *exclusion* is deliberately broader than permission to render.
// Keep explicit AO markers inside identifiers too (e.g. MXAOFFXIV, SSAOPlus).
inline bool aoText(std::string_view text){auto s=words(text);if(has(s,{"ao","dao","sao","ambient occlusion","ambient obscurance","directional occlusion","ssdo"}))return true;
    std::string id(text);std::transform(id.begin(),id.end(),id.begin(),fold);
    for(auto tag:{"ssao","mxao","gtao","hbao","ssdo","rtao","hdao","vxao","gbao","nnao","cacao","ambientocclusion","ambientobscurance"})if(id.find(tag)!=id.npos)return true;
    return text.find("AO")!=text.npos;}
enum Kind { unknown, geometry, lens, depthLens, setup, deferredSetup };
inline Kind kind(const std::string &s){
    if(has(s,{"launchpad"}))return deferredSetup;
    if(has(s,{"placeholder","setup","helper","buffer","mask","debug","display","visualize","visualizer","inspect","preview","generator","output","denoise","denoiser"}))return setup;
    if(has(s,{"fog","bloom"}))return lens;
    if(has(s,{"dof","adof","do f","depth of field","bokeh"}))return depthLens;
    if(has(s,{"focus"}))return lens;
    if(has(s,{"ao","ssao","mxao","qmxao","gtao","xegtao","hbao","hdao","vxao","gbao","rtao","nnao","cacao","assao","sao","dao","ssdo","ambient occlusion","ambient obscurance","directional occlusion","ssgi","rtgi","ddgi","rsmgi","gi","sdil","global illumination","indirect lighting","ssr","ssrt","reflections","reflection","reflective"}))return geometry;
    return unknown;
}
// A tiny lexer, not a second FX compiler. ReShade is authoritative about which
// techniques exist. Inspect their own pass targets; quoted tooltips/comments
// cannot masquerade as passes/includes. Unrecognized syntax stays pre-HUD.
struct Layout {std::vector<std::string> t; unsigned techniques=0;bool deferred=false,foreign=false;std::vector<std::string> depths;
    explicit Layout(std::string_view src){for(size_t i=0;i<src.size();){char c=src[i];if((unsigned char)c<=32){++i;continue;}if(src.substr(i,2)=="//"){i=src.find('\n',i);if(i==src.npos)break;continue;}if(src.substr(i,2)=="/*"){i=src.find("*/",i+2);if(i==src.npos)break;i+=2;continue;}
        size_t a=i++;if(c=='\"'){while(i<src.size()&&src[i]!='\"'){if(src[i]=='\\'&&i+1<src.size()&&src[i+1]=='\"')++i;++i;}if(i<src.size())++i;}
        else if(lower(c)||upper(c)||digit(c)||c=='_')while(i<src.size()&&(lower(src[i])||upper(src[i])||digit(src[i])||src[i]=='_'))++i;
        t.emplace_back(src.substr(a,i-a));}
      for(size_t i=0;i+3<t.size();++i){if(t[i]=="technique"||t[i]=="technique11")++techniques;
        if(t[i]=="#"&&t[i+1]=="include"){auto f=t[i+2];std::transform(f.begin(),f.end(),f.begin(),fold);
            if(f=="\"reshade.fxh\""){depths.emplace_back("V__ReShade__DepthBufferTex");depths.emplace_back("DepthBufferTex");}
            else if(f=="\"quint_common.fxh\""){depths.emplace_back("V__qUINT__DepthBufferTex");depths.emplace_back("DepthBufferTex");}
            else if(f.find("mmx_deferred.fxh\"")!=f.npos)deferred=true;
            else if(f!="\"reshadeui.fxh\""&&f.find("mmx_")==f.npos)foreign=true;}
        if((t[i]=="texture"||t[i]=="texture2D"||t[i]=="texture2d")&&t[i+2]==":"){if(t[i+3]=="DEPTH")depths.insert(depths.begin(),t[i+1]);else if(t[i+3]!="COLOR")foreign=true;}}
    }
    bool declares(std::string_view tech)const{for(size_t i=0;i+1<t.size();++i)if((t[i]=="technique"||t[i]=="technique11")&&t[i+1]==tech)return true;return false;}
    bool sceneOutput(std::string_view tech)const{bool found=false;for(size_t i=0;i+2<t.size();++i){if((t[i]!="technique"&&t[i]!="technique11")||t[i+1]!=tech)continue;if(found)return false;found=true;size_t j=i+2;
        if(t[j]=="<"){while(j<t.size()&&t[j]!=">")++j;++j;}if(j>=t.size()||t[j++]!="{")return false;
        bool color=false;int nesting=1,conditional=0;for(;j<t.size()&&nesting;++j){if(t[j]=="#"&&j+1<t.size()){auto &d=t[j+1];if(d=="if"||d=="ifdef"||d=="ifndef")++conditional;else if(d=="endif")--conditional;}
            if(nesting==1&&t[j]=="pass"){++j;if(j<t.size()&&t[j]!="{")++j;if(j==t.size()||t[j++]!="{")return false;bool pixel=false,target=false;for(;j<t.size()&&t[j]!="}";++j){pixel|=t[j]=="PixelShader";target|=t[j]=="RenderTarget"||t[j]=="RenderTarget0"||t[j]=="ComputeShader";if(t[j]=="{")return false;}color=pixel&&!target&&!conditional;}
            else if(t[j]=="{")++nesting;else if(t[j]=="}")--nesting;}if(nesting||conditional||!color)return false;}return found;}
};
inline Phase classify(std::string_view name,Kind k,const Layout &fx,bool hidden){if(hidden)return post;
    if(fx.foreign||fx.depths.empty())return post;
    if(k==deferredSetup&&fx.deferred)return launch;
    return k==geometry&&fx.sceneOutput(name)?(fx.deferred?inspectDeferred:opaque):post;}
}
