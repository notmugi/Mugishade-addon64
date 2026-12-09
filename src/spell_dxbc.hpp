#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace spell_dxbc {
inline void put32(uint8_t *p,uint32_t v) { for(unsigned i=0;i<4;++i) p[i]=uint8_t(v>>(8*i)); }
inline uint32_t word(const uint8_t *p) { return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24); }
// RFC 1321 compression with the DXBC (not standard MD5) final block layout.
inline void compress(uint32_t (&h)[4], const uint8_t *block) {
    static constexpr uint32_t k[]={
        0xd76aa478u,0xe8c7b756u,0x242070dbu,0xc1bdceeeu,0xf57c0fafu,0x4787c62au,0xa8304613u,0xfd469501u,
        0x698098d8u,0x8b44f7afu,0xffff5bb1u,0x895cd7beu,0x6b901122u,0xfd987193u,0xa679438eu,0x49b40821u,
        0xf61e2562u,0xc040b340u,0x265e5a51u,0xe9b6c7aau,0xd62f105du,0x02441453u,0xd8a1e681u,0xe7d3fbc8u,
        0x21e1cde6u,0xc33707d6u,0xf4d50d87u,0x455a14edu,0xa9e3e905u,0xfcefa3f8u,0x676f02d9u,0x8d2a4c8au,
        0xfffa3942u,0x8771f681u,0x6d9d6122u,0xfde5380cu,0xa4beea44u,0x4bdecfa9u,0xf6bb4b60u,0xbebfbc70u,
        0x289b7ec6u,0xeaa127fau,0xd4ef3085u,0x04881d05u,0xd9d4d039u,0xe6db99e5u,0x1fa27cf8u,0xc4ac5665u,
        0xf4292244u,0x432aff97u,0xab9423a7u,0xfc93a039u,0x655b59c3u,0x8f0ccc92u,0xffeff47du,0x85845dd1u,
        0x6fa87e4fu,0xfe2ce6e0u,0xa3014314u,0x4e0811a1u,0xf7537e82u,0xbd3af235u,0x2ad7d2bbu,0xeb86d391u,
    };
    static constexpr unsigned shifts[]={7,12,17,22, 5,9,14,20, 4,11,16,23, 6,10,15,21};
    uint32_t a=h[0],b=h[1],c=h[2],d=h[3];
    for(unsigned i=0;i<64;++i){unsigned r=i/16,g;uint32_t f;
        switch(r){case 0:f=(b&c)|(~b&d);g=i;break;case 1:f=(b&d)|(c&~d);g=(5*i+1)%16;break;
        case 2:f=b^c^d;g=(3*i+5)%16;break;default:f=c^(b|~d);g=7*i%16;break;}
        uint32_t v=a+f+k[i]+word(block+4*g);unsigned s=shifts[4*r+i%4];
        a=d;d=c;c=b;b+=(v<<s)|(v>>(32-s));
    }
    h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;
}
inline void sign(std::vector<uint8_t>& out){
    const uint8_t *p=out.data()+20; const size_t len=out.size()-20;size_t n=len;
    uint32_t h[]={0x67452301,0xefcdab89,0x98badcfe,0x10325476};
    for(;n>=64;n-=64,p+=64)compress(h,p);
    uint8_t tail[64]={};
    if(n>=56){std::memcpy(tail,p,n);tail[n]=0x80;compress(h,tail);std::memset(tail,0,sizeof tail);}
    else{std::memcpy(tail+4,p,n);tail[4+n]=0x80;}
    put32(tail,uint32_t(len*8));put32(tail+60,(uint32_t(len*8)>>2)|1);compress(h,tail);
    for(unsigned i=0;i<4;++i)put32(out.data()+4+4*i,h[i]);
}
inline std::vector<uint8_t> assemble(const std::vector<uint8_t>& isgn,const std::vector<uint8_t>& osgn,const std::vector<uint8_t>& shex){
    const std::vector<uint8_t>* sections[]={&isgn,&osgn,&shex};const char *tags[]={"ISGN","OSGN","SHEX"};
    size_t total=44;for(auto s:sections){if(s->empty()||s->size()>16*1024*1024)return {};total+=8+((s->size()+3)&~size_t(3));}
    std::vector<uint8_t> out(total);auto p=out.data();std::memcpy(p,"DXBC",4);put32(p+20,1);put32(p+24,uint32_t(total));put32(p+28,3);
    size_t off=44;for(unsigned i=0;i<3;++i){auto &s=*sections[i];put32(p+32+4*i,uint32_t(off));std::memcpy(p+off,tags[i],4);put32(p+off+4,uint32_t(s.size()));std::memcpy(p+off+8,s.data(),s.size());off+=8+((s.size()+3)&~size_t(3));}
    sign(out);return out;
}
}
