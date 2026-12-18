#pragma once
#include <stdint.h>

namespace swd {
enum class Mode { LINE, CLASSIC, DORMANT };
struct Result {
    uint8_t turnaround = 0, ack = 0, parity = 0;
    uint32_t id = 0;
    bool parityOk = false;
};

template<class Bus> void send(Bus& b, uint64_t v, unsigned n) {
    for (unsigned i=0;i<n;++i) b.write((v>>i)&1);
}
template<class Bus> void ones(Bus& b) { send(b, UINT64_MAX, 56); }
template<class Bus> void select(Bus& b, Mode m) {
    b.drive();
    ones(b);
    if (m == Mode::CLASSIC) {
        send(b,0xe79e,16);
    } else if (m == Mode::DORMANT) {
        // Allow a previously selected SWD or JTAG port to enter dormant state.
        send(b,0xe3bc,16); ones(b); send(b,0x33bbbbba,31);
        send(b,0xff,8);
        send(b,UINT64_C(0x86852d956209f392),64);
        send(b,UINT64_C(0x19bc0ea2e3ddafe9),64);
        send(b,0x1a0,12);
    }
    ones(b); send(b,0,8);
}

template<class Bus> Result readId(Bus& b, Mode mode) {
    Result r;
    select(b,mode);
    send(b,0xa5,8); // DP read, address 0 (DPIDR), LSB first.
    b.release();
    r.turnaround=b.read();
    for(unsigned i=0;i<3;++i) r.ack |= uint8_t(b.read())<<i;
    if(r.ack==1) {
        unsigned parity=0;
        for(unsigned i=0;i<32;++i) {
            unsigned bit=b.read(); r.id |= uint32_t(bit)<<i; parity^=bit;
        }
        r.parity=b.read(); r.parityOk=(parity==r.parity);
        b.read(); // turnaround; do not drive during target phase
        b.drive(); send(b,0,8);
    } else {
        // Leave the wire undriven during the possible remainder of an error response.
        for(unsigned i=0;i<34;++i) b.read();
    }
    b.stop();
    return r;
}
}
