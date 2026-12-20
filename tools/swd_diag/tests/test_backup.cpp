#include "backup.h"
#include <cassert>
#include <map>
#include <vector>
#include <string>
#include <utility>

struct Log {
    std::vector<std::pair<std::string,uint32_t>> values;
    std::string error;
    void note(const char* msg) { error=msg; }
    void value(const char* key,uint32_t v) { values.emplace_back(key,v); }
};

struct Model {
    std::map<uint32_t,uint32_t> regs;
    std::vector<std::pair<uint32_t,uint32_t>> writes;
    bool error=false, timeout=false, stuckEnable=false;
    uint32_t failAddress=0;
    unsigned copyCount=0;
    static uint32_t flashWord(uint32_t address) { return address ^ 0xf15412b9u; }
    Model(bool clock=false) {
        regs[swd::dmaClockReg] = 0x100 | unsigned(clock);
        for (unsigned i=0;i<8;++i) regs[swd::dmaChannel+i*20]=0;
        for (unsigned i=1;i<5;++i) regs[swd::dmaChannel+i*4]=0x10*i;
        for (unsigned i=0;i<swd::backupWords;++i) regs[swd::backupScratch+4*i]=0xface4321u+i;
    }
    bool backupRead(uint32_t a,uint32_t& v) { v=regs[a];return true; }
    bool backupWrite(uint32_t a,uint32_t v) {
        assert(swd::backupWriteAllowed(a));
        writes.emplace_back(a,v);
        if(a==failAddress) return false;
        if(a==swd::dmaClear) { regs[swd::dmaFlags]&=~v;return true; }
        if(a==swd::dmaChannel && !v && stuckEnable && copyCount) return true;
        regs[a]=v;
        if(a==swd::dmaChannel && (v&1)) {
            assert(v==0x6ac1);
            assert(regs[swd::dmaClockReg]&1);
            const uint32_t source=regs[a+8], dest=regs[a+12];
            assert(source>=swd::backupFlashBase && source+1024<=swd::backupFlashBase+swd::backupFlashSize);
            assert(dest==swd::backupScratch && regs[a+4]==swd::backupWords);
            ++copyCount;
            // Always simulate one overwritten word even on a failed transfer.
            regs[dest]=flashWord(source);
            if(error) regs[swd::dmaFlags]=9;
            else if(!timeout) {
                for(unsigned i=0;i<swd::backupWords;++i) regs[dest+4*i]=flashWord(source+4*i);
                regs[a+4]=0; regs[swd::dmaFlags]=7;
            }
        }
        return true;
    }
};
int main() {
    assert(!swd::backupWriteAllowed(0x08000000));
    assert(!swd::backupWriteAllowed(0x1ffff800));
    assert(!swd::backupWriteAllowed(0x40022010));
    assert(!swd::backupWriteAllowed(swd::dmaChannel+20));
    assert(!swd::backupWriteAllowed(swd::backupScratch+1024));
    assert(!swd::backupWriteAllowed(swd::backupScratch+1));
    for(unsigned pass=0;pass<2;++pass) {
        for(uint32_t offset=0;offset<swd::backupFlashSize;offset+=swd::backupSize) {
            Model m(pass); Log log;
            m.regs[swd::dmaFlags]=0;
            auto before=m.regs;
            swd::Backup<Model,Log> b(m,log);
            assert(b.run(offset)); assert(log.error.empty()); assert(m.copyCount==1);
            assert(m.regs==before);
            assert(log.values.size()==258);
            assert(log.values[0].first=="BACKUP_BLOCK" && log.values[0].second==swd::backupFlashBase+offset);
            uint32_t words[swd::backupWords];
            for(unsigned i=0;i<swd::backupWords;++i) {
                words[i]=Model::flashWord(swd::backupFlashBase+offset+4*i);
                assert(log.values[1+i].first=="BACKUP_WORD" && log.values[1+i].second==words[i]);
            }
            assert(log.values.back().first=="BACKUP_CRC");
            assert(log.values.back().second==swd::backupCrc(words));
        }
    }
    uint32_t zero[swd::backupWords]={};
    assert(swd::backupCrc(zero)==0xefb5af2eu);
    for(unsigned mode=0;mode<6;++mode) {
        Model m; Log log;
        m.regs[swd::dmaFlags]=0;
        uint32_t offset=0;
        if(mode==0) m.regs[swd::dmaChannel+140]=1; // eighth channel
        if(mode==1) m.regs[swd::dmaFlags]=0x20;
        if(mode==2) m.error=true;
        if(mode==3) m.timeout=true;
        if(mode==4) offset=swd::backupFlashSize;
        if(mode==5) offset=1;
        auto before=m.regs;
        swd::Backup<Model,Log> b(m,log);
        assert(!b.run(offset)); assert(log.values.empty());
        if(mode==0) before[swd::dmaClockReg]|=1; // cleanup leaves clock on for active DMA
        assert(m.regs==before);
        assert(m.copyCount==unsigned(mode==2 || mode==3));
    }
    // A channel that cannot be disabled must never be followed by SRAM writes.
    Model stuck; Log stuckLog; stuck.stuckEnable=true;
    swd::Backup<Model,Log> stuckBackup(stuck,stuckLog);
    assert(!stuckBackup.run(0)); assert(stuckLog.values.empty());
    assert(stuckLog.error=="BACKUP_CLEANUP_CHANNEL_FAILED");
    for(const auto& w:stuck.writes)
        assert(w.first<swd::backupScratch || w.first>=swd::backupScratch+swd::backupSize);
    // Do not emit a block if cleanup fails.
    Model m; Log log; m.failAddress=swd::backupScratch+4;
    swd::Backup<Model,Log> b(m,log);
    assert(!b.run(0)); assert(log.values.empty());
}
