#include "swd.h"
#include <cassert>
#include <vector>
struct Fake {
    std::vector<bool> tx, rx;
    unsigned pos=0;
    bool driving=false, stopped=false;
    void drive(){driving=true;}
    void release(){driving=false;}
    void write(bool v){assert(driving);tx.push_back(v);}
    bool read(){assert(!driving && pos<rx.size());return rx[pos++];}
    void stop(){driving=false;stopped=true;}
};
int main(){
    Fake b; const uint32_t id=0x2ba01477; unsigned parity=0;
    b.rx={true,true,false,false};
    for(unsigned i=0;i<32;i++){bool bit=(id>>i)&1;b.rx.push_back(bit);parity^=bit;}
    b.rx.push_back(parity);b.rx.push_back(false);
    auto r=swd::readId(b,swd::Mode::CLASSIC);
    assert(r.ack==1 && r.id==id && r.parityOk && b.stopped);
    unsigned request=0;const unsigned offset=56+16+56+8;
    for(unsigned i=0;i<8;i++)request|=unsigned(b.tx[offset+i])<<i;
    assert(request==0xa5 && b.pos==38);
    for(unsigned ack=0;ack<8;ack++) if(ack!=1) {
        Fake f;f.rx.assign(38,false);for(unsigned i=0;i<3;i++)f.rx[i+1]=(ack>>i)&1;
        auto error=swd::readId(f,swd::Mode::LINE);
        assert(error.ack==ack && f.stopped && !error.parityOk && f.pos==38);
        assert(f.tx.size()==128);
    }
    Fake d;d.rx.assign(38,true);swd::readId(d,swd::Mode::DORMANT);assert(d.stopped);
    // First bytes of dormant alert are FF 92 F3 09 62 95 2D 85 86 E9 AF DD E3 A2 0E BC 19.
    const unsigned start=56+16+56+31+8;
    const unsigned expected[]={0x92,0xf3,0x09,0x62,0x95,0x2d,0x85,0x86,0xe9,0xaf,0xdd,0xe3,0xa2,0x0e,0xbc,0x19};
    for(unsigned n=0;n<16;n++){unsigned v=0;for(unsigned i=0;i<8;i++)v|=unsigned(d.tx[start+n*8+i])<<i;assert(v==expected[n]);}
}
