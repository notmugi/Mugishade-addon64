#pragma once
#include "family_detect.hpp"
#include <cstdint>
namespace family {
struct Entry {uint64_t id;Phase phase;bool engineOnly;bool strict=false;};
struct Plan {std::vector<uint64_t> early,late,skipped;bool split=false,opaqueAO=false;void clear(){early.clear();late.clear();skipped.clear();split=opaqueAO=false;}
    void build(const std::vector<Entry> &enabled){clear();bool strict=false,engine=false,haveLaunch=false,badOrder=false,needLaunch=false;
        for(auto e:enabled){strict|=e.strict||e.phase==blocked;engine|=e.engineOnly;if(e.phase==launch)haveLaunch=true;if(e.phase==consumer){badOrder|=!haveLaunch;needLaunch=true;}}
        // In a mixed preset keep the old stock-stack behavior only if no AO can leak.
        if(!strict&&(engine||badOrder))return;
        for(auto e:enabled){if(e.phase==native||e.phase==atmosphere)continue;
            bool runEarly=e.phase==opaque||e.phase==consumer||(needLaunch&&!badOrder&&e.phase==launch);
            if(e.phase==blocked||e.engineOnly||(e.phase==consumer&&badOrder)||(e.strict&&!runEarly)){skipped.push_back(e.id);continue;}
            opaqueAO|=runEarly&&e.strict;(runEarly?early:late).push_back(e.id);}
        for(auto e:enabled)if(e.phase==atmosphere)early.push_back(e.id); // after opaque RGB, never in late post
        split=strict||!early.empty();if(!split)late.clear();
    }
};
}
