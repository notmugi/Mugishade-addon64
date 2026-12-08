#pragma once
#include <fstream>
#include <unordered_map>
#include "effect_preprocessor.hpp"
#include "effect_parser.hpp"
#include "effect_codegen.hpp"
// Use the pinned ReShadeFX SM5 front end. No driver compilation, assembly,
// cache-file guessing, or runtime pointers into ReShade's private structures.
namespace family {
struct PassInputs { bool known=false, deferred=false, external=false; std::string depth; };
using EffectInputs=std::unordered_map<std::string,PassInputs>;
inline EffectInputs inspectInputs(reshadefx::preprocessor &pp,const std::filesystem::path &path,bool perf){
    pp.add_macro_definition("BUFFER_RCP_WIDTH","(1.0 / BUFFER_WIDTH)");pp.add_macro_definition("BUFFER_RCP_HEIGHT","(1.0 / BUFFER_HEIGHT)");
    if(!pp.append_string("#define tex2Doffset(s,c,o) tex2D(s,c,o)\n#define tex2Dlodoffset(s,c,o) tex2Dlod(s,c,o)\n#define tex2Dgather(s,t,c) tex2Dgather##c(s,t)\n#define tex2Dgatheroffset(s,t,o,c) tex2Dgather##c(s,t,o)\n#define tex2Dgather0 tex2DgatherR\n#define tex2Dgather1 tex2DgatherG\n#define tex2Dgather2 tex2DgatherB\n#define tex2Dgather3 tex2DgatherA\n") || !pp.append_file(path))return {};
    // These runtime-generated inputs are not published by the effect API or
    // vary with the private RT. Don't infer independence across such branches.
    auto supported=[](const std::filesystem::path &p){std::ifstream in(p,std::ios::binary);if(!in)return false;std::string text((std::istreambuf_iterator<char>(in)),{});for(auto marker:{"ADDON_","__APPLICATION__","__RESHADE_PERMUTATION__","BUFFER_COLOR_"})if(text.find(marker)!=text.npos)return false;return true;};
    if(!supported(path))return {};for(auto &p:pp.included_files())if(!supported(p))return {};
    std::unique_ptr<reshadefx::codegen> gen(reshadefx::create_codegen_hlsl(50,false,perf));reshadefx::parser parser;
    if(!parser.parse(pp.output(),gen.get()))return {};
    EffectInputs result;const auto &m=gen->module();
    for(auto &t:m.techniques){auto &inputs=result[t.name];inputs.known=!t.passes.empty();
        auto binding=[&](const std::string &name,bool sampled){
            inputs.deferred|=name.rfind("V__Deferred__",0)==0;
            for(auto &tex:m.textures)if(tex.unique_name==name){
                if(sampled && tex.semantic=="DEPTH")inputs.depth=name;
                else if(!tex.semantic.empty() && tex.semantic!="COLOR")inputs.external=true;
                return;
            }
            inputs.known=false;
        };
        for(auto &p:t.passes){for(auto b:p.texture_bindings)binding(m.samplers[b.index].texture_name,true);
            for(auto b:p.storage_bindings)binding(m.storages[b.index].texture_name,false);}
    }
    return result;
}
}
