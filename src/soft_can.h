#pragma once
#include "capture.h"
// Decode a candidate starting at SOF. Return only CRC-valid classical CAN frames.
inline bool decodeCan(const uint8_t *raw, unsigned n, Frame &f) {
    uint8_t b[128]{}; unsigned k=0, i=0, run=0, prev=1, target=0;
    bool ext=false;
    for(;i<n && k<sizeof(b);) {
        unsigned v=raw[i++];
        if(run==5){if(v==prev)return false;prev=v;run=1;continue;}
        run=v==prev?run+1:1;prev=v;b[k++]=v;
        if(k==1 && v)return false;
        if(k==14)ext=b[13];
        unsigned header=ext?39:19;
        if(k==header){
            unsigned dlc=0;for(unsigned j=header-4;j<header;j++)dlc=(dlc<<1)|b[j];
            if(dlc>8)return false;
            bool rtr=b[ext?32:12];target=header+(rtr?0:8*dlc)+15;
        }
        if(target && k==target)break;
    }
    if(!target||k!=target)return false;
    if(run==5){if(i>=n||raw[i++]==prev)return false;}
    if(n-i<10||raw[i]!=1||raw[i+2]!=1)return false;
    for(unsigned j=3;j<10;j++)if(raw[i+j]!=1)return false;
    unsigned crc=0;for(unsigned j=0;j<k-15;j++){unsigned x=((crc>>14)&1)^b[j];crc=(crc<<1)&0x7fff;if(x)crc^=0x4599;}
    unsigned got=0;for(unsigned j=k-15;j<k;j++)got=(got<<1)|b[j];if(crc!=got)return false;
    if(ext?(b[12]!=1||b[33]||b[34]):b[14])return false;
    f={};for(unsigned j=1;j<=11;j++)f.id=(f.id<<1)|b[j];
    if(ext)for(unsigned j=14;j<32;j++)f.id=(f.id<<1)|b[j];
    bool rtr=b[ext?32:12];f.flags=(ext?1:0)|(rtr?2:0);
    unsigned header=ext?39:19;for(unsigned j=header-4;j<header;j++)f.dlc=(f.dlc<<1)|b[j];
    if(!rtr)for(unsigned j=0;j<f.dlc;j++)for(unsigned z=0;z<8;z++)f.data[j]=(f.data[j]<<1)|b[header+j*8+z];
    return true;
}
