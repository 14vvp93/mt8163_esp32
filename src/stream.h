#pragma once
#include "capture.h"

// Zero-based, per-run cursor. The wire format is independent of struct padding.
namespace Phone {
constexpr size_t HEADER=44, STRIDE=22, LIMIT=512;
inline void put(uint8_t *p,uint64_t v,unsigned bytes=4) {
    while(bytes--) { *p++=uint8_t(v); v>>=8; }
}
inline size_t pack(uint8_t *p,const Capture &c,uint64_t cursor,uint32_t run,
                   int rate,int active,int error,uint32_t missed,uint32_t overrun,uint32_t bus) {
    const uint64_t oldest=c.received-c.logCount;
    if(cursor>c.received) cursor=0;
    if(cursor<oldest) cursor=oldest;
    size_t count=c.received-cursor>LIMIT?LIMIT:size_t(c.received-cursor);
    put(p,run); put(p+4,rate); put(p+8,active); put(p+12,error);
    put(p+16,missed); put(p+20,overrun); put(p+24,bus);
    put(p+28,cursor,8); put(p+36,c.received,8);
    for(size_t i=0;i<count;i++) {
        const Frame &f=c.log[(cursor+i)%Capture::LOG];
        uint8_t *q=p+HEADER+i*STRIDE;
        put(q,f.us,8); put(q+8,f.id); q[12]=f.flags; q[13]=f.dlc;
        memcpy(q+14,f.data,8);
    }
    return HEADER+count*STRIDE;
}
}
