#pragma once
#include <filesystem>
#include <fstream>
#include <set>
#include "pass_inputs.hpp"
#include <unordered_map>
// Lazy for each effect reload: index paths once, read only candidate .fx files.
// API returns basenames, so only accept a unique matching technique declaration.
struct FamilySources {
    using Path=std::filesystem::path;
    std::set<Path> includeDirs;
    bool indexed=false; std::unordered_map<std::string,std::vector<Path>> paths;
    std::unordered_map<std::string,std::vector<family::Layout>> cache;
    void index(effect_runtime *r){indexed=true;size_t n=0;reshade::get_reshade_base_path(nullptr,&n);if(!n||n>32768)return;
        std::vector<char> base(n);reshade::get_reshade_base_path(base.data(),&n);Path root=std::filesystem::u8path(base.data());
        if(!reshade::get_config_value(r,"GENERAL","EffectSearchPaths",nullptr,&n)||!n||n>65536)return;
        std::vector<char> list(n);reshade::get_config_value(r,"GENERAL","EffectSearchPaths",list.data(),&n);
        auto visit=[&](const auto &item){const auto &p=item.path();std::error_code ec;if(item.is_directory(ec)){includeDirs.insert(p);return;}if(p.extension()!=L".fx")return;auto &files=paths[p.filename().u8string()];if(std::find(files.begin(),files.end(),p)==files.end())files.push_back(p);};
        for(const char *s=list.data();*s;s+=strlen(s)+1){auto dir=(root/std::filesystem::u8path(s)).lexically_normal();bool recurse=dir.filename()==L"**";if(recurse)dir=dir.parent_path();std::error_code ec;auto opt=std::filesystem::directory_options::skip_permission_denied;
            includeDirs.insert(dir);if(recurse){for(std::filesystem::recursive_directory_iterator i(dir,opt,ec),end;i!=end&&!ec;i.increment(ec))visit(*i);}else for(std::filesystem::directory_iterator i(dir,opt,ec),end;i!=end&&!ec;i.increment(ec))visit(*i);}
    }
    const family::Layout *get(effect_runtime *r,const char *file,const char *tech){if(!indexed)index(r);auto [it,fresh]=cache.try_emplace(file);if(fresh){for(auto &p:paths[file]){std::ifstream in(p,std::ios::binary|std::ios::ate);auto n=in.tellg();if(n<=0||n>2*1024*1024){it->second.clear();return nullptr;}std::string src(size_t(n),' ');in.seekg(0);if(!in.read(src.data(),n)){it->second.clear();return nullptr;}it->second.emplace_back(src);}}
        const family::Layout *found=nullptr;for(auto &fx:it->second)if(fx.declares(tech)){if(found)return nullptr;found=&fx;}return found;}
    std::unordered_map<Path,family::EffectInputs> inputs;
    family::PassInputs reads(effect_runtime *r,const char *file,const char *tech,const family::Layout *fx){
        auto &all=cache.at(file);auto &p=paths.at(file).at(size_t(fx-all.data()));auto [it,fresh]=inputs.try_emplace(p);
        if(fresh)it->second=inspect(r,file,p);
        auto found=it->second.find(tech);return found!=it->second.end()?found->second:family::PassInputs{};
    }
    family::EffectInputs inspect(effect_runtime *r,const char *file,const Path &p){reshadefx::preprocessor pp;
        uint32_t w,h;r->get_screenshot_width_and_height(&w,&h);bool perf=false;reshade::get_config_value(r,"GENERAL","PerformanceMode",perf);
        pp.add_macro_definition("__RESHADE__","60703");pp.add_macro_definition("__RESHADE_PERFORMANCE_MODE__",perf?"1":"0");pp.add_macro_definition("BUFFER_WIDTH",std::to_string(w));pp.add_macro_definition("BUFFER_HEIGHT",std::to_string(h));
        for(auto [name,prop]:{std::pair{"__RENDERER__",device_properties::api_version},{"__DEVICE__",device_properties::device_id},{"__VENDOR__",device_properties::vendor_id}}){uint32_t v;if(!r->get_device()->get_property(prop,&v))return {};pp.add_macro_definition(name,std::to_string(v));}
        for(const char *scope:{file,"PRESET","GLOBAL"}){size_t n=0;if(!r->get_preprocessor_definition_for_effect(scope,nullptr,nullptr,&n)||!n||n>65536)return {};
            std::vector<char> names(n);if(!r->get_preprocessor_definition_for_effect(scope,nullptr,names.data(),&n))return {};
            for(auto name=names.data();*name;name+=strlen(name)+1){size_t len=0;if(!r->get_preprocessor_definition_for_effect(scope,name,nullptr,&len)||!len||len>65536)return {};
                std::vector<char> val(len);if(!r->get_preprocessor_definition_for_effect(scope,name,val.data(),&len))return {};pp.add_macro_definition(name,*val.data()?val.data():"1");}}
        for(auto &dir:includeDirs)pp.add_include_path(dir);return family::inspectInputs(pp,p,perf);
    }
};
