#include "diagnostic.h"
#include <cassert>
#include <vector>
#include <string>
#include <utility>
struct Wire {
    std::vector<bool> tx,rx;
    unsigned pos=0;
    bool driving=false;
    void drive(){driving=true;}
    void release(){driving=false;}
    void write(bool v){assert(driving);tx.push_back(v);}
    bool read(){assert(!driving && pos<rx.size());return rx[pos++];}
    void reply(unsigned ack,bool read,uint32_t d=0,bool bad=false) {
        rx.push_back(false);
        for(unsigned i=0;i<3;++i)rx.push_back((ack>>i)&1);
        if(ack==1 && read) {
            for(unsigned i=0;i<32;++i)rx.push_back((d>>i)&1);
            rx.push_back(swd::parity32(d)^bad);
        }
        if(ack==1 || ack==2 || ack==4)rx.push_back(false);
    }
    void wr(){reply(1,false);}
    void rd(uint32_t d){reply(1,true,d);}
    void ap(uint32_t d){rd(0xdeadbeef);rd(d);}
};
struct Log {
    std::vector<std::pair<std::string,uint32_t>> values;
    std::string failure;
    void value(const char* n,uint32_t d){values.emplace_back(n,d);}
    void error(const char* n,swd::Status){failure=n;}
    void note(const char* n){failure=n;}
};
unsigned bits(const std::vector<bool>& tx,unsigned offset,unsigned n) {
    unsigned d=0; for(unsigned i=0;i<n;++i)d|=unsigned(tx.at(offset+i))<<i;return d;
}
void checkTransaction(const Wire& b,unsigned& p,bool ap,bool read,unsigned addr,uint32_t d=0) {
    assert(bits(b.tx,p,8)==swd::request(ap,read,addr));p+=8;
    if(!read) { assert(bits(b.tx,p,32)==d);p+=32;assert(bits(b.tx,p++,1)==swd::parity32(d)); }
    assert(bits(b.tx,p,8)==0);p+=8;
}
int main() {
    assert(swd::request(false,true,0)==0xa5);
    assert(swd::request(false,false,0)==0x81);
    assert(swd::request(false,true,4)==0x8d);
    assert(swd::request(false,false,4)==0xa9);
    assert(swd::request(false,false,8)==0xb1);
    assert(swd::request(true,true,12)==0x9f);
    Wire b; Log l;
    b.rd(0x2ba01477);b.wr();b.rd(0);b.wr();b.wr();b.rd(0xf0000000);
    b.wr();b.ap(0x24770011);b.ap(0xe00ff003);b.ap(0);b.wr();b.ap(0x23000042);
    b.wr();b.ap(0x23000042);
    const uint32_t addr[]={0xe000ed00,0x08000000,0x08000004,0x08002800,0x08002804};
    for(unsigned i=0;i<5;++i){b.wr();b.ap(i?0x12345678:0x410fc241);}
    b.rd(0xf0000000);
    swd::Diagnostic<Wire,Log> diag(b,l);assert(diag.run());assert(b.pos==b.rx.size());assert(l.failure.empty());
    unsigned p=56+16+56+8;
    auto rd=[&](bool ap,unsigned a){checkTransaction(b,p,ap,true,a);};
    auto wr=[&](bool ap,unsigned a,uint32_t d){checkTransaction(b,p,ap,false,a,d);};
    auto apr=[&](unsigned a){rd(true,a);rd(false,12);};
    rd(false,0);wr(false,8,0);rd(false,4);wr(false,0,0x1e);wr(false,4,0x50000000);rd(false,4);
    wr(false,8,0xf0);apr(12);apr(8);apr(4);wr(false,8,0);apr(0);
    wr(true,0,0x23000002);apr(0);
    for(auto a:addr){wr(true,4,a);apr(12);}
    rd(false,4);assert(p==b.tx.size());
    Wire f;Log fl;f.rd(0x2ba01477);f.wr();f.rd(0);f.reply(4,false);
    swd::Diagnostic<Wire,Log> fail(f,fl);assert(!fail.run());assert(fl.failure=="ABORT_CLEAR_STICKY");assert(f.pos==f.rx.size());
    Wire w;Log wl;for(unsigned i=0;i<16;++i)w.reply(2,true);
    swd::Diagnostic<Wire,Log> wait(w,wl);assert(!wait.run());assert(w.pos==w.rx.size());assert(wl.failure=="DPIDR");
    Wire q;Log ql;q.reply(1,true,0x2ba01477,true);
    swd::Diagnostic<Wire,Log> parity(q,ql);assert(!parity.run());assert(ql.failure=="DPIDR");
    Wire x;Log xl;x.rd(0x2ba01477);x.wr();x.rd(1);
    swd::Diagnostic<Wire,Log> overrun(x,xl);assert(!overrun.run());assert(xl.failure=="OVERRUN_MODE_UNSUPPORTED");
}
