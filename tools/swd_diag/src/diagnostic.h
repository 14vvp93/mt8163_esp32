#pragma once
#include "swd.h"
#include "backup.h"
#include "recovery.h"

namespace swd {
inline unsigned parity32(uint32_t data) {
    unsigned p=0;
    for(unsigned i=0;i<32;++i) p^=(data>>i)&1;
    return p;
}
inline uint8_t request(bool ap, bool read, unsigned addr) {
    unsigned bits=unsigned(ap)|(unsigned(read)<<1)|(addr&12);
    return uint8_t(0x81|(bits<<1)|(parity32(bits)<<5));
}
enum class Status { OK, WAIT, FAULT, INVALID, PARITY };
template<class Bus> Status transfer(Bus& b, bool ap, bool read, unsigned addr, uint32_t& data) {
    send(b,request(ap,read,addr),8);
    b.release(); b.read(); // host-to-target turnaround
    unsigned ack=0;
    for(unsigned i=0;i<3;++i) ack|=unsigned(b.read())<<i;
    if(ack!=1 && ack!=2 && ack!=4) return Status::INVALID;
    if(ack==1 && read) {
        data=0;
        for(unsigned i=0;i<32;++i) data|=uint32_t(b.read())<<i;
        const bool valid=b.read()==parity32(data);
        b.read(); b.drive(); send(b,0,8);
        return valid?Status::OK:Status::PARITY;
    }
    // WAIT/FAULT have no data phase with ORUNDETECT disabled.
    b.read(); b.drive();
    if(ack==1) { send(b,data,32); send(b,parity32(data),1); }
    send(b,0,8);
    return ack==1?Status::OK:ack==2?Status::WAIT:Status::FAULT;
}
template<class Bus,class Log> class Diagnostic {
    Bus& b; Log& log;
    friend class Backup<Diagnostic<Bus,Log>,Log>;
    friend class Recovery<Diagnostic<Bus,Log>,Log>;
    bool op(const char* name,bool ap,bool read,unsigned addr,uint32_t& data) {
        Status s=Status::WAIT;
        for(unsigned i=0;i<16 && s==Status::WAIT;++i)
            s=transfer(b,ap,read,addr,data);
        if(s!=Status::OK) { log.error(name,s); return false; }
        return true;
    }
    bool dpRead(const char* name,unsigned addr,uint32_t& d) {
        if(!op(name,false,true,addr,d)) return false;
        log.value(name,d); return true;
    }
    bool dpWrite(const char* name,unsigned addr,uint32_t d) { return op(name,false,false,addr,d); }
    bool apRead(const char* name,unsigned addr,uint32_t& d) {
        uint32_t posted=0;
        return op(name,true,true,addr,posted) && dpRead(name,12,d);
    }
    bool apWrite(const char* name,unsigned addr,uint32_t d) {
        // Only CSW and TAR. Never DRW or banked data writes.
        return (addr==0 || addr==4) && op(name,true,false,addr,d);
    }
    bool memory(const char* name,uint32_t addr,uint32_t& d) {
        return apWrite("TAR",4,addr) && apRead(name,12,d);
    }
    // Only the DMA clock bit may be changed by this diagnostic.
    bool dmaClockWrite(uint32_t value) {
        uint32_t current=0;
        if(!memory("RCC_AHB_BEFORE",0x40021014,current)) return false;
        if((current^value)&~1u) return false;
        if(!apWrite("TAR",4,0x40021014) || !op("RCC_DMA_WRITE",true,false,12,value)) return false;
        uint32_t actual=0;
        return memory("RCC_AHB_AFTER",0x40021014,actual) && actual==value;
    }
    bool backupRead(uint32_t addr, uint32_t& value) {
        uint32_t posted = 0;
        return apWrite("BACKUP_TAR",4,addr) &&
            op("BACKUP_READ",true,true,12,posted) &&
            op("BACKUP_RDBUFF",false,true,12,value);
    }
    bool backupWrite(uint32_t addr, uint32_t value) {
        if (!backupWriteAllowed(addr) || (addr == dmaClear && value != 0x0f)) return false;
        if (addr == dmaClockReg) return dmaClockWrite(value);
        if (!apWrite("BACKUP_TAR",4,addr) ||
            !op("BACKUP_WRITE",true,false,12,value)) return false;
        uint32_t v = 0;
        // Drain posted transactions and reject sticky bus errors.
        return op("BACKUP_WRITE_DRAIN",false,true,12,v) &&
            op("BACKUP_WRITE_STATUS",false,true,4,v) && !(v&0xb2);
    }
    bool recoveryRead(uint32_t addr,uint32_t& value) {return backupRead(addr,value);}
    bool recoveryWrite(uint32_t addr,uint32_t value) {
        if(!recoveryWriteAllowed(addr,value)) return false;
        if(addr==rccCtrl) {
            uint32_t old=0;
            if(!recoveryRead(addr,old) || (old^value)&~1u) return false;
        }
        if(!apWrite("RECOVERY_TAR",4,addr) ||
           !op("RECOVERY_WRITE",true,false,12,value)) return false;
        uint32_t v=0;
        return op("RECOVERY_WRITE_DRAIN",false,true,12,v) &&
            op("RECOVERY_WRITE_STATUS",false,true,4,v) && !(v&0xb2);
    }
    bool dmaLoopback() {
        uint32_t ob=0,id=0,vtor=0;
        if(!memory("LOOPBACK_OB",0x4002201c,ob) || (ob&0x80000003u)!=2u ||
           !memory("LOOPBACK_ID",0xe0042000,id) || id!=0x31244317 ||
           !memory("LOOPBACK_VTOR",0xe000ed08,vtor) || vtor!=0x08002800)
            {log.note("LOOPBACK_TARGET_MISMATCH");return false;}
        Backup<Diagnostic<Bus,Log>,Log> test(*this,log);
        return test.loopback();
    }
    bool dmaStatus() {
        uint32_t clock=0, d=0;
        if(!memory("RCC_AHB",0x40021014,clock)) return false;
        // Read-only stage: never touch an active DMA controller.
        if(!(clock&1)) { log.note("DMA_CLOCK_OFF"); return true; }
        if(!memory("DMA_STATUS",0x40020000,d)) return false;
        for(unsigned i=0;i<8;++i) {
            log.value("DMA_CHANNEL",i+1);
            if(!memory("DMA_CTRL",0x40020008+20*i,d)) return false;
            if(!memory("DMA_COUNT",0x4002000c+20*i,d)) return false;
        }
        return true;
    }
public:
    Diagnostic(Bus& bus,Log& logger):b(bus),log(logger){}
    bool loopbackRun() {
        // Reuse established debug initialization and then run the SRAM test.
        if(!run(true)) return false;
        return dmaLoopback();
    }
    bool run(bool statusOnly=false, bool hardware=false, bool preflight=false, bool survey=false, uint32_t offset=0, bool dma=false, uint32_t dumpOffset=0xffffffff, RecoveryMode recovery=RecoveryMode::None, const uint8_t* image=nullptr) {
        const bool backup = dumpOffset != 0xffffffff;
        select(b,Mode::CLASSIC);
        uint32_t d=0;
        if(!dpRead("DPIDR",0,d) || d!=0x2ba01477) return false;
        if(!dpWrite("ABORT_CLEAR_STICKY",0,0x1e)) return false;
        if(!dpWrite("SELECT",8,0) || !dpRead("CTRL_STAT_INITIAL",4,d)) return false;
        // Stop if unexpected overrun mode (it changes WAIT/FAULT framing).
        if(d&1) { log.note("OVERRUN_MODE_UNSUPPORTED"); return false; }
        if(!dpWrite("ABORT_CLEAR_STICKY",0,0x1e) ||
           !dpWrite("CTRL_STAT_POWER",4,0x50000000)) return false;
        bool powered=false;
        for(unsigned i=0;i<32;++i) {
            if(!op("CTRL_STAT_POWER",false,true,4,d)) return false;
            if((d&0xa0000000)==0xa0000000) { powered=true; break; }
        }
        log.value("CTRL_STAT_POWER",d);
        if(!powered) { log.note("POWER_ACK_TIMEOUT"); return false; }
        if(!dpWrite("SELECT_AP0_BANK_F",8,0xf0) || !apRead("AP0_IDR",12,d)) return false;
        if(((d>>13)&15)!=8 || (d&15)!=1) { log.note("AP0_NOT_AHB_MEM_AP"); return false; }
        if(!apRead("AP0_BASE",8,d) || !apRead("AP0_CFG",4,d) ||
           !dpWrite("SELECT_AP0_BANK_0",8,0) || !apRead("AP0_CSW",0,d)) return false;
        if(!(d&0x40)) { log.note("MEM_AP_DEVICE_DISABLED"); return false; }
        // AHB-AP standard privileged data access, word size, no auto-increment.
        if(!apWrite("CSW",0,0x23000002) || !apRead("AP0_CSW_CONFIG",0,d)) return false;
        if((d&0x77)!=0x42) { log.note("CSW_CONFIG_REJECTED"); return false; }
        if(!memory("CPUID",0xe000ed00,d)) return false;
        if((d>>24)!=0x41) { log.note("CPUID_NOT_ARM"); return false; }
        if(recovery != RecoveryMode::None) {
            Recovery<Diagnostic<Bus,Log>,Log> restore(*this,log);
            if(!restore.run(recovery,image)) return false;
        } else if(statusOnly || hardware || preflight || survey || dma || backup) {
            // N32G43x candidate: read the latched option status, not option bytes.
            if(!memory("N32_CANDIDATE_FLASH_OB",0x4002201c,d)) return false;
            if(d&1) log.note("CANDIDATE_OPTION_BYTE_ERROR");
            if(backup && ((d&0x80000003u)!=2u)) { log.note("BACKUP_OPTION_STATUS_MISMATCH"); return false; }
            log.value("CANDIDATE_RDP1",(d>>1)&1);
            log.value("CANDIDATE_RDP2",(d>>31)&1);
            if(!memory("N32_CANDIDATE_FLASH_STS",0x4002200c,d)) return false;
            if(backup && (d&1)) { log.note("BACKUP_FLASH_BUSY"); return false; }
            if(!memory("CANDIDATE_DBG_ID",0xe0042000,d)) return false;
            if(dma && (d!=0x31244317 || !dmaStatus())) return false;
            if(backup) {
                if(d != 0x31244317 || !memory("VTOR",0xe000ed08,d) || d != 0x08002800) {
                    log.note("BACKUP_EXPECTED_N32G432_APP_BOOT"); return false;
                }
                Backup<Diagnostic<Bus,Log>,Log> dump(*this,log);
                if(!dump.run(dumpOffset)) return false;
            }
            if(survey) {
                if(d!=0x31244317) return false;
                if(offset>=0x8000 || (offset&255)) return false;
                log.value("SRAM_BLOCK_ADDRESS",0x20000000+offset);
                for(uint32_t addr=0x20000000+offset;addr<0x20000100+offset;addr+=4) {
                    if(!memory("SRAM_WORD",addr,d)) return false;
                }
            }
            if(preflight) {
                if(d!=0x31244317) return false;
                if(!memory("RCC_AHB",0x40021014,d)) return false;
                const bool dmaClock = d & 1;
                log.value("DMA_CLOCK_ENABLED",dmaClock);
                if(dmaClock) {
                    if(!memory("DMA_STATUS",0x40020000,d)) return false;
                } else log.note("DMA_CLOCK_OFF_REGISTERS_UNVERIFIED");
                for(uint32_t addr=0x20000014;addr<=0x20000024;addr+=4) {
                    log.value("VERSION_ADDRESS",addr);
                    if(!memory("VERSION_WORD",addr,d)) return false;
                }
                for(uint32_t addr=0x20004000;addr<0x20008000;addr+=0x400) {
                    log.value("SAMPLE_ADDRESS",addr);
                    if(!memory("SAMPLE_WORD",addr,d)) return false;
                }
                log.note("SRAM_SAMPLES_DO_NOT_PROVE_UNUSED_MEMORY");
                if(!memory("VTOR",0xe000ed08,d)) return false;
                if(!memory("SRAM_FIRST",0x20000000,d)) return false;
                if(!memory("SRAM_LAST",0x20007ffc,d)) return false;
            }
            if(hardware) {
                if(d!=0x31244317) return false;
                struct Reg { const char* name; uint32_t addr; };
                const Reg regs[]={
                    {"VTOR",0xe000ed08},
                    {"RCC_CTRL",0x40021000},
                    {"RCC_CFG",0x40021004},
                    {"RCC_AHB",0x40021014},
                    {"RCC_APB2",0x40021018},
                    {"RCC_APB1",0x4002101c},
                    {"GPIOA_MODE",0x40010800},
                    {"GPIOA_AFL",0x40010820},
                    {"GPIOA_AFH",0x40010824},
                    {"GPIOB_MODE",0x40010c00},
                    {"GPIOC_MODE",0x40011000},
                    {"USART1_BRR",0x40013808},
                    {"USART1_CTRL",0x4001380c},
                    {"CAN_BTR",0x4000641c},
                    {"ADC_CTRL1",0x40020804},
                    {"ADC_CTRL2",0x40020808},
                    {"DMA_STATUS",0x40020000},
                    {"SRAM_SAMPLE",0x20000000},
                };
                for(const auto& reg:regs) if(!memory(reg.name,reg.addr,d)) return false;
            }
        } else if(!memory("FLASH_08000000",0x08000000,d) ||
           !memory("FLASH_08000004",0x08000004,d) ||
           !memory("FLASH_08002800",0x08002800,d) ||
           !memory("FLASH_08002804",0x08002804,d)) return false;
        if(!dpRead("CTRL_STAT_FINAL",4,d)) return false;
        if(d&0xb2) { log.note("STICKY_ERROR"); return false; }
        return true;
    }
};
}
