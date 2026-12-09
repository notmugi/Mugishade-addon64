// c++ -std=c++17 tests/spell_patch.cpp -o /tmp/spell_patch && /tmp/spell_patch
// Synthetic PS 5.0 fixture: no game or SDK required.
#include "../src/spell_patch.hpp"
#include <algorithm>
#include <cassert>

using Bytes=std::vector<uint8_t>;
using Words=std::vector<uint32_t>;
static Bytes bytes(const Words &words) {
    Bytes b(4*words.size());
    for (size_t i=0;i<words.size();++i) spell_dxbc::put32(b.data()+4*i,words[i]);
    return b;
}
static Bytes input(unsigned semantic) {
    auto b=bytes({1,8,32,semantic,0,3,7,7});
    b.insert(b.end(),{'T','E','X','C','O','O','R','D',0,0,0,0}); return b;
}
static Bytes outputs() {
    auto b=bytes({2,8,56,0,0,3,0,15,56,1,0,3,1,15});
    b.insert(b.end(),{'S','V','_','T','a','r','g','e','t',0,0,0}); return b;
}
static Bytes code(bool declare) {
    Words w={0x50,0};
    if (declare) w.insert(w.end(),{0x03001062,0x00101012,7});
    w.insert(w.end(),{0x03000065,0x001020f2,0,0x03000065,0x001020f2,1,0x02000068,3,
                      0x05000036,0x001020f2,0,0x00100e46,1,0x0100003e});
    w[1]=uint32_t(w.size()); return bytes(w);
}
static bool contains(const Bytes &blob,const Words &seq) {
    auto needle=bytes(seq);
    return std::search(blob.begin(),blob.end(),needle.begin(),needle.end())!=blob.end();
}
int main() {
    for (unsigned family : {1u,2u,3u}) for (bool declare : {false,true}) {
        auto isgn=input(family==1?3:family==2?2:4), osgn=outputs(), shex=code(declare);
        auto run=[&](){auto shader=spell_dxbc::assemble(isgn,osgn,shex); return spell_patch::make(shader.data(),shader.size(),family);};
        auto blob=run(); assert(!blob.empty());
        // The widened input and copied resource declarations, private target,
        // expanded temp range, redirected game output and restoration.
        assert(contains(blob,{0x03001062,0x00101072,7}));
        assert(contains(blob,{0x04001858,0x00107000,125,0x5555}));
        assert(contains(blob,{0x03000065,0x001020f2,2,0x02000068,6,0x05000036,0x001000f2,5,0x00100e46,1,
                              0x05000036,0x001020f2,0,0x00100e46,5}));
        assert(contains(blob,{0x08000038,0x00102042,2}));
        assert(blob[spell_dxbc::word(blob.data()+32)+8+29]==7); // ISGN used mask
        assert(run()==blob);
        isgn[12]=42; assert(run().empty()); isgn[12]=family==1?3:family==2?2:4;
        isgn[28]=1; assert(run().empty()); isgn[28]=7;
        osgn[28]=7; assert(run().empty()); osgn[28]=15;
        shex.back()=0; assert(run().empty()); shex=code(declare);
        shex.insert(shex.end()-4,{0x3f,0,0,1}); shex[4]++; assert(run().empty()); // retc
    }
    auto shader=spell_dxbc::assemble(input(3),outputs(),code(false));
    auto run=[&](){return spell_patch::make(shader.data(),shader.size(),1);};
    for (size_t n=0;n<shader.size();++n) assert(spell_patch::make(shader.data(),n,1).empty());
    assert(spell_patch::make(nullptr,shader.size(),1).empty());
    assert(spell_patch::make(shader.data(),shader.size(),4).empty());
    shader[32]=shader[36]; assert(run().empty()); // overlapping chunk table entries
    shader[32]=255; assert(run().empty());
}
