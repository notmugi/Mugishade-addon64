#pragma once
#include "spell_dxbc.hpp"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

// Called only after the caller has identified an exact spell pixel shader.
// All register rewrites are limited to the operand shapes used by that corpus.
namespace spell_patch {
namespace detail {
using Byte = std::uint8_t;
using Word = std::uint32_t;
using Bytes = std::vector<Byte>;
using Words = std::vector<Word>;

inline Word read(const Byte *p) {
    return Word(p[0]) | Word(p[1]) << 8 | Word(p[2]) << 16 | Word(p[3]) << 24;
}
inline void put(Byte *p, Word x) {
    for (unsigned i = 0; i != 4; ++i) p[i] = Byte(x >> (8*i));
}
struct View { const Byte *p = nullptr; std::size_t n = 0; };
struct Chunks { View inputs, outputs, code; };
inline bool chunks(const Byte *p, std::size_t n, Chunks &c) {
    // Largest marker is < 24 KiB. Bound allocations even for bad input.
    if (!p || n < 32 || n > 1024*1024 || std::memcmp(p,"DXBC",4) || read(p+20)!=1 || read(p+24)!=n) return false;
    Word count = read(p+28);
    if (count > (n-32)/4 || count > 64) return false;
    std::size_t ends[64]{}, starts[64]{};
    for (Word i = 0; i < count; ++i) {
        std::size_t o = read(p+32+4*i);
        if ((o & 3) || o < 32+4*count || o > n-8) return false;
        std::size_t len = read(p+o+4);
        if (len > n-o-8) return false;
        starts[i]=o; ends[i]=o+8+len;
        for (Word j=0; j<i; ++j) if (o < ends[j] && starts[j] < ends[i]) return false;
        View *dst = nullptr;
        if (!std::memcmp(p+o,"ISGN",4)) dst=&c.inputs;
        if (!std::memcmp(p+o,"OSGN",4)) dst=&c.outputs;
        if (!std::memcmp(p+o,"SHEX",4)) dst=&c.code;
        if (dst) { if (dst->p) return false; *dst={p+o+8,len}; }
    }
    return c.inputs.p && c.outputs.p && c.code.p;
}
inline bool signatures(View in, View out, Word semantic, Word &reg, Bytes &isgn, Bytes &osgn) {
    if (in.n < 8 || read(in.p+4)!=8 || read(in.p)>128 || read(in.p) > (in.n-8)/24) return false;
    const Word rows=read(in.p);
    bool found=false;
    for (Word i=0; i<rows; ++i) {
        const auto off=8+24*i, name=read(in.p+off);
        if (name<8+24*rows || name>=in.n || !std::memchr(in.p+name,0,in.n-name)) return false;
        if (read(in.p+off+4)!=semantic || in.n-name<9 || std::memcmp(in.p+name,"TEXCOORD",9)) continue;
        if (found || (in.p[off+20]&7)!=7) return false;
        reg=read(in.p+off+16);
        if (reg>=32) return false;
        isgn.assign(in.p,in.p+in.n); isgn[off+21]|=7; found=true;
    }
    if (!found || out.n<56 || read(out.p)!=2 || read(out.p+4)!=8) return false;
    osgn.resize(92); put(osgn.data(),3); put(osgn.data()+4,8);
    for (Word i=0; i<2; ++i) {
        auto row=out.p+8+24*i;
        Word name=read(row);
        if (name<56 || name>out.n || out.n-name<10 || out.p[name+9]!=0 || read(row+16)!=i || read(row+20)!=15) return false;
        for (unsigned j=0; j<9; ++j) {
            Byte ch=out.p[name+j]; if (ch>='a' && ch<='z') ch-='a'-'A';
            if (ch!="SV_TARGET"[j]) return false;
        }
        auto dst=osgn.data()+8+24*i;
        std::memcpy(dst,row,24); put(dst,80);
    }
    auto last=osgn.data()+56;
    std::memcpy(last,osgn.data()+8,24); put(last+4,2); put(last+16,2);
    std::memcpy(last+24,"SV_TARGET\0\xab\xab",12);
    return true;
}
inline constexpr Word moment[] = {
#include "moment_bytes.inc"
};
// Fixed instruction boundaries within our own compiled helper, not game code.
inline constexpr std::size_t resource=3, world=7, temps=16, body=18, ret=103;
static_assert(sizeof(moment)/sizeof(*moment)==ret+1 && moment[1]==ret+1 &&
              moment[resource]==0x04001858 && moment[resource+2]==125 &&
              moment[world]==0x03001062 && moment[temps]==0x02000068 && moment[ret]==0x0100003e);

// Advance over an opcode/operand and any extended tokens belonging to it.
inline bool skip(const Words &w, std::size_t &j, std::size_t end) {
    do { if (j>=end) return false; } while (w[j++] >> 31);
    return true;
}
inline bool append_helper(Words &w, Word base, Word reg, Word color) {
    for (std::size_t i=body; i<ret;) {
        const auto len=(moment[i]>>24)&127;
        if (!len || len>ret-i) return false;
        auto j=w.size(); w.insert(w.end(),moment+i,moment+i+len); i+=len;
        auto end=w.size();
        if (!skip(w,j,end)) return false;
        while (j<end) {
            const auto at=j; Word token=w[j], kind=(token>>12)&255;
            if (((token>>22)&7) || !skip(w,j,end)) return false;
            if (kind==4) { // immediate32, scalar or vec4
                auto n=(token&3)==1 ? 1u : 4u;
                if (n>end-j) return false;
                j+=n; continue;
            }
            if (((token>>20)&3)!=1 || j==end) return false;
            auto &idx=w[j++];
            switch (kind) {
            case 0: if (idx>=moment[temps+1]) return false; idx+=base; break;
            case 1: if (idx==0) idx=reg; else if (idx==1) {w[at]-=0x1000; idx=color;} else return false; break;
            case 2: idx=2; break;
            case 7: if (idx!=125) return false; break;
            default: return false;
            }
        }
    }
    return true;
}
inline bool program(View code, Word reg, Bytes &shex) {
    if (code.n<12 || code.n%4 || read(code.p)!=0x50 || read(code.p+4)!=code.n/4) return false;
    Words a(code.n/4);
    for (std::size_t i=0; i<a.size(); ++i) a[i]=read(code.p+4*i);
    if (a.back()!=moment[ret]) return false;
    const auto missing=a.size();
    auto temp=missing, output=missing, input=missing;
    Word base=0, color=0; bool wrote=false, returned=false;
    for (std::size_t i=2; i<a.size();) {
        const Word op=a[i]&2047, len=(a[i]>>24)&127;
        if (!len || len>a.size()-i || op==53 || op==63) return false; // customdata / retc
        if (op==62) { if (i!=a.size()-1) return false; returned=true; }
        if (op==88 && (len<3 || a[i+2]==125)) return false;
        if (op==104) {
            if (len!=2 || temp!=missing || a[i+1]>4096-moment[temps+1]-1) return false;
            temp=i; base=a[i+1]; color=base+moment[temps+1]; a[i+1]=color+1;
        } else if (op==101) {
            if (len!=3 || a[i+2]>1) return false;
            if (!a[i+2]) { if (output!=missing) return false; output=i; }
        } else if (op>=98 && op<=100) {
            if (len<3) return false;
            if (a[i+2]==reg) {
                if (input!=missing || a[i]!=moment[world]) return false;
                input=i; a[i+1]|=0x70;
            }
        } else if (temp!=missing && op!=62) {
            // Redirect only a simple masked first destination o0, preserving
            // its mask and the rest of the original instruction verbatim.
            auto j=i; const auto end=i+len;
            if (!skip(a,j,end)) return false;
            if (end-j>=2 && (a[j]&0xffffff0f)==0x00102002 && !a[j+1]) {
                a[j]-=0x2000; a[j+1]=color; wrote=true;
            }
        }
        i+=len;
    }
    if (!returned || !wrote || temp==missing || output>=temp || (input!=missing && input>=temp)) return false;
    // Insert declarations in the original order, then restore o0 before
    // appending the private o2 calculation and the original terminal ret.
    Words w; w.reserve(a.size()+128);
    w.insert(w.end(),a.begin(),a.begin()+output);
    if (input==missing) w.insert(w.end(),{moment[world],moment[world+1],reg});
    w.insert(w.end(),moment+resource,moment+resource+4);
    w.insert(w.end(),a.begin()+output,a.begin()+temp);
    w.insert(w.end(),{a[output],a[output+1],2});
    w.insert(w.end(),a.begin()+temp,a.end()-1);
    w.insert(w.end(),{0x05000036,0x001020f2,0,0x00100e46,color});
    if (!append_helper(w,base,reg,color)) return false;
    w.push_back(moment[ret]); w[1]=Word(w.size());
    shex.resize(4*w.size());
    for (std::size_t i=0; i<w.size(); ++i) put(shex.data()+4*i,w[i]);
    return true;
}
} // namespace detail

inline std::vector<std::uint8_t> make(const void *bytes, std::size_t size, unsigned family) {
    using namespace detail;
    if (family<1 || family>3) return {};
    Chunks c; Word reg=0;
    Bytes isgn,osgn,shex;
    if (!chunks(static_cast<const Byte*>(bytes),size,c) ||
        !signatures(c.inputs,c.outputs,family==1?3:family==2?2:4,reg,isgn,osgn) ||
        !program(c.code,reg,shex)) return {};
    return spell_dxbc::assemble(isgn,osgn,shex);
}
} // namespace spell_patch
