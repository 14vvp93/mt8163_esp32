#include "recovery.h"
#include <cassert>
#include <map>
#include <vector>
#include <string>
#include <utility>

struct Log {
    std::string last;
    unsigned pages=0,readbacks=0;
    void note(const char* msg) {last=msg;}
    void value(const char* name,uint32_t) {
        std::string n=name;
        if(n=="RECOVERY_PAGE_VERIFIED") ++pages;
        if(n=="RECOVERY_READBACK") ++readbacks;
    }
};

struct Model {
    std::map<uint32_t,uint32_t> regs;
    std::vector<uint32_t> flash;
    unsigned writes=0, optionErase=0, pageErase=0, programmed=0;
    bool haltOk=true, badRead=false;
    Model(bool protectedMode):flash(swd::backupFlashSize/4,0xffffffffu) {
        regs[0xe0042000]=0x31244317;
        regs[swd::flashOb]=protectedMode?0x03fffc1e:0x03fffc1c;
        regs[swd::optionBase]=protectedMode?0xf807ff00:0xf8075aa5;
        for(unsigned i=1;i<5;++i) regs[swd::optionBase+4*i]=0xffffffffu;
        regs[swd::flashCtrl]=0x80;
        regs[swd::flashStatus]=0;
    }
    bool recoveryRead(uint32_t a,uint32_t& v) {
        if(a>=swd::backupFlashBase && a<swd::backupFlashBase+swd::backupFlashSize) {
            v=flash[(a-swd::backupFlashBase)/4];
            if(badRead && programmed && a==swd::backupFlashBase) v^=1;
        } else v=regs[a];
        return true;
    }
    bool recoveryWrite(uint32_t a,uint32_t v) {
        assert(swd::recoveryWriteAllowed(a,v));
        ++writes;
        if(a==swd::rccCtrl) {regs[a]=v|2;return true;}
        if(a==swd::flashKey) {if(v==0xcdef89ab) regs[swd::flashCtrl]&=~0x80u;return true;}
        if(a==swd::flashOptKey) {if(v==0xcdef89ab) regs[swd::flashCtrl]|=0x200;return true;}
        if(a==swd::flashStatus) {regs[a]&=~v;return true;}
        if(a==swd::dhcsr) {regs[a]=haltOk?(1u<<17):0;return true;}
        if(a==swd::flashCtrl) {
            regs[a]=v&~0x40u;
            if(v&0x40) {
                assert(!(v&0x80));
                if(v&0x20) {
                    assert(v&0x200);
                    ++optionErase;
                    for(unsigned i=0;i<5;++i) regs[swd::optionBase+4*i]=0xffffffff;
                } else if(v&2) {
                    ++pageErase;
                    const unsigned p=(regs[swd::flashAddr]-swd::backupFlashBase)/4;
                    assert(p+swd::pageSize/4<=flash.size());
                    for(unsigned i=0;i<swd::pageSize/4;++i) flash[p+i]=0xffffffff;
                } else assert(false);
            }
            return true;
        }
        if(a==swd::optionBase) {
            assert(regs[swd::flashCtrl]&0x10);
            regs[a]=0xf8075aa5;
            return true;
        }
        if(a>=swd::backupFlashBase && a<swd::backupFlashBase+swd::backupFlashSize) {
            assert(regs[swd::dhcsr]&(1u<<17));
            assert(regs[swd::flashCtrl]&1);
            const unsigned i=(a-swd::backupFlashBase)/4;
            assert((flash[i]&v)==v);
            flash[i]=v;++programmed;
            return true;
        }
        regs[a]=v;
        return true;
    }
};

int main() {
    std::vector<uint8_t> image(swd::backupFlashSize,0xff);
    image[0]=0x12; image[1]=0x34; image[0x2800]=0x56;
    assert(!swd::recoveryWriteAllowed(swd::optionBase+16,0));
    assert(!swd::recoveryWriteAllowed(swd::optionBase,0x00070000));
    assert(!swd::recoveryWriteAllowed(swd::backupFlashBase+swd::backupFlashSize,0));
    assert(!swd::recoveryWriteAllowed(swd::flashAddr,swd::backupFlashBase+4));
    for(unsigned mode=0;mode<5;++mode) {
        Model m(true);Log l;
        if(mode==0) {
            swd::Recovery<Model,Log> r(m,l);assert(r.run(swd::RecoveryMode::Info,nullptr));assert(!m.writes);
            continue;
        }
        if(mode==1) m.regs[swd::optionBase+4]=0x12345678;
        if(mode==2) m.regs[swd::flashOb]|=0x80000000;
        if(mode==3) m.regs[0xe0042000]=0;
        swd::Recovery<Model,Log> r(m,l);
        assert(!r.run(swd::RecoveryMode::Unlock,mode==4?nullptr:image.data()));
        assert(!m.writes);
    }
    Model u(true);Log ul;
    swd::Recovery<Model,Log> unlock(u,ul);
    assert(unlock.run(swd::RecoveryMode::Unlock,image.data()));
    assert(u.optionErase==1 && u.pageErase==0 && !u.programmed);
    assert(u.regs[swd::optionBase]==0xf8075aa5 && u.regs[swd::flashCtrl]&0x80);
    Model p(true);Log pl;
    swd::Recovery<Model,Log> protectedRestore(p,pl);
    assert(!protectedRestore.run(swd::RecoveryMode::Restore,image.data()));assert(!p.writes);
    Model m(false);Log l;
    m.flash[0]=0; // stale programmed page requires erase
    swd::Recovery<Model,Log> restore(m,l);
    assert(restore.run(swd::RecoveryMode::Restore,image.data()));
    assert(m.pageErase==1 && m.programmed==2 && !m.optionErase);
    assert(m.flash[0]==0xffff3412 && m.flash[0x2800/4]==0xffffff56);
    assert(l.pages==64 && l.readbacks==64 && l.last=="RECOVERY_FULL_IMAGE_MATCH");
    assert(m.regs[swd::flashCtrl]&0x80);
    Model h(false);Log hl;h.haltOk=false;
    swd::Recovery<Model,Log> cannotHalt(h,hl);
    assert(!cannotHalt.run(swd::RecoveryMode::Restore,image.data()));
    assert(!h.programmed && !h.pageErase);
    Model f(false);Log fl;f.badRead=true;
    swd::Recovery<Model,Log> mismatch(f,fl);
    assert(!mismatch.run(swd::RecoveryMode::Restore,image.data()));
    assert(fl.last!="RECOVERY_FULL_IMAGE_MATCH");
    assert(f.regs[swd::flashCtrl]&0x80);
}
