#pragma once
#include <stdint.h>
#include "backup.h"

namespace swd {
enum class RecoveryMode { None, Info, Unlock, Restore };
constexpr uint32_t flashKey=0x40022004, flashOptKey=0x40022008;
constexpr uint32_t flashStatus=0x4002200c, flashCtrl=0x40022010;
constexpr uint32_t flashAddr=0x40022014, flashOb=0x4002201c;
constexpr uint32_t optionBase=0x1ffff800, rccCtrl=0x40021000;
constexpr uint32_t dhcsr=0xe000edf0, pageSize=0x800;

inline bool recoveryWriteAllowed(uint32_t addr,uint32_t value) {
    if (addr&3) return false;
    if (addr>=backupFlashBase && addr<backupFlashBase+backupFlashSize) return true;
    if (addr==optionBase) return value==0x000700a5;
    if (addr==flashKey || addr==flashOptKey)
        return value==0x45670123 || value==0xcdef89ab;
    if (addr==flashStatus) return value==0x7c;
    if (addr==flashAddr) return value>=backupFlashBase &&
        value<backupFlashBase+backupFlashSize && !(value&(pageSize-1));
    if (addr==dhcsr) return value==0xa05f0003;
    return addr==flashCtrl || addr==rccCtrl;
}

template<class Access,class Log> class Recovery {
    Access& a; Log& log;
    uint32_t options[5]={}, ob=0;
    bool controlTouched=false;
    bool read(uint32_t addr,uint32_t& value) {return a.recoveryRead(addr,value);}
    bool write(uint32_t addr,uint32_t value) {return recoveryWriteAllowed(addr,value) && a.recoveryWrite(addr,value);}
    bool fail(const char* msg) {log.note(msg);return false;}
    bool inspect() {
        uint32_t value=0;
        if (!read(0xe0042000,value) || value!=0x31244317) return fail("RECOVERY_WRONG_MCU");
        if (!read(flashOb,ob)) return false;
        log.value("RECOVERY_FLASH_OB",ob);
        for (unsigned i=0;i<5;++i) {
            if (!read(optionBase+4*i,options[i])) return false;
            log.value("RECOVERY_OPTION_ADDRESS",optionBase+4*i);
            log.value("RECOVERY_OPTION_WORD",options[i]);
        }
        if (!read(flashStatus,value)) return false;
        log.value("RECOVERY_FLASH_STS",value);
        if (!read(flashCtrl,value)) return false;
        log.value("RECOVERY_FLASH_CTRL",value);
        return true;
    }
    bool profile(bool locked) {
        if ((ob&0x80000003u)!=(locked?2u:0u)) return fail("RECOVERY_RDP_STATE");
        if (options[0]!=(locked?0xf807ff00u:0xf8075aa5u)) return fail("RECOVERY_USER_OPTIONS_DIFFER");
        for (unsigned i=1;i<5;++i)
            if (options[i]!=0xffffffffu) return fail("RECOVERY_OTHER_OPTIONS_DIFFER");
        return true;
    }
    bool waitReady() {
        for (unsigned i=0;i<16384;++i) {
            uint32_t v=0;
            if (!read(flashStatus,v)) return false;
            if (!(v&1)) {
                if (v&0x5c) {log.value("RECOVERY_FLASH_ERROR",v);return false;}
                return true;
            }
        }
        return fail("RECOVERY_FLASH_BUSY_TIMEOUT");
    }
    bool ctrl(uint32_t set,uint32_t clear) {
        uint32_t v=0;
        return read(flashCtrl,v) && write(flashCtrl,(v&~clear)|set);
    }
    bool unlockController(bool option) {
        uint32_t v=0;
        if (!read(flashStatus,v) || (v&1)) return fail("RECOVERY_FLASH_BUSY");
        if (!read(flashCtrl,v) || (v&0x77)) return fail("RECOVERY_FLASH_MODE_ACTIVE");
        if (!read(rccCtrl,v) || !write(rccCtrl,v|1)) return false;
        bool ready=false;
        for (unsigned i=0;i<1024;++i) {
            if (!read(rccCtrl,v)) return false;
            if (v&2) {ready=true;break;}
        }
        if (!ready) return fail("RECOVERY_HSI_TIMEOUT");
        controlTouched=true;
        if (!read(flashCtrl,v)) return false;
        if ((v&0x80) && (!write(flashKey,0x45670123) || !write(flashKey,0xcdef89ab))) return false;
        if (!read(flashCtrl,v) || (v&0x80)) return fail("RECOVERY_FLASH_LOCKED");
        if (option) {
            if (!(v&0x200) && (!write(flashOptKey,0x45670123) || !write(flashOptKey,0xcdef89ab))) return false;
            if (!read(flashCtrl,v) || !(v&0x200)) return fail("RECOVERY_OPTIONS_LOCKED");
        }
        return write(flashStatus,0x7c);
    }
    bool lockController() {
        if (!controlTouched) return true;
        uint32_t v=0;
        if (!read(flashStatus,v) || (v&1)) return fail("RECOVERY_CONTROLLER_NOT_IDLE");
        if (!read(flashCtrl,v)) return false;
        if (!(v&0x80) && (!ctrl(0x80u,0x277u) || !read(flashCtrl,v) || !(v&0x80)))
            return fail("RECOVERY_LOCK_FAILED");
        controlTouched=false;
        return true;
    }
    bool removeRdp() {
        if (!profile(true) || !unlockController(true)) return false;
        // Vendor sequence, matching the known stock reference. RDP2 is never programmed.
        if (!ctrl(0x20,0) || !ctrl(0x40,0) || !waitReady() ||
            !write(flashStatus,0x7c) || !ctrl(0,0x20)) return false;
        if (!ctrl(0x10,0) || !write(optionBase,0x000700a5) || !waitReady() ||
            !ctrl(0,0x10)) return false;
        uint32_t v=0;
        if (!read(optionBase,v) || v!=0xf8075aa5u) return fail("RECOVERY_OPTION_VERIFY");
        for (unsigned i=1;i<5;++i)
            if (!read(optionBase+4*i,v) || v!=0xffffffffu) return fail("RECOVERY_OPTION_VERIFY");
        log.note("RECOVERY_POWER_CYCLE_REQUIRED");
        return true;
    }
    static uint32_t word(const uint8_t* image,uint32_t offset) {
        return uint32_t(image[offset]) | (uint32_t(image[offset+1])<<8) |
            (uint32_t(image[offset+2])<<16) | (uint32_t(image[offset+3])<<24);
    }
    bool halt() {
        uint32_t v=0;
        if (!write(dhcsr,0xa05f0003)) return false;
        for(unsigned i=0;i<1024;++i) {
            if (!read(dhcsr,v)) return false;
            if (v&(1u<<17)) return true;
        }
        return fail("RECOVERY_CORE_NOT_HALTED");
    }
    bool verify(const uint8_t* image,uint32_t begin,uint32_t end) {
        for (uint32_t off=begin;off<end;off+=4) {
            uint32_t v=0;
            if (!read(backupFlashBase+off,v)) return false;
            if (v!=word(image,off)) {log.value("RECOVERY_MISMATCH",backupFlashBase+off);return false;}
        }
        return true;
    }
    bool restore(const uint8_t* image) {
        if (!profile(false) || !halt()) return false;
        if (!unlockController(false)) return false;
        for (uint32_t p=0;p<backupFlashSize;p+=pageSize) {
            bool equal=true,erased=true;
            for (uint32_t off=p;off<p+pageSize;off+=4) {
                uint32_t v=0;
                if (!read(backupFlashBase+off,v)) return false;
                equal &= v==word(image,off);
                erased &= v==0xffffffffu;
            }
            if (!equal) {
                log.value("RECOVERY_PAGE",backupFlashBase+p);
                if (!erased) {
                    if (!ctrl(2,0) || !write(flashAddr,backupFlashBase+p) ||
                        !ctrl(0x40,0) || !waitReady() || !ctrl(0,2)) return false;
                }
                if (!ctrl(1,0)) return false;
                for (uint32_t off=p;off<p+pageSize;off+=4) {
                    const uint32_t v=word(image,off);
                    if (v!=0xffffffffu && (!write(backupFlashBase+off,v) || !waitReady())) return false;
                }
                if (!ctrl(0,1)) return false;
            }
            if (!verify(image,p,p+pageSize)) return false;
            log.value("RECOVERY_PAGE_VERIFIED",backupFlashBase+p);
        }
        if (!lockController()) return false;
        // A complete second direct readback, including the unused FF region.
        for (uint32_t p=0;p<backupFlashSize;p+=pageSize) {
            if (!verify(image,p,p+pageSize)) return false;
            log.value("RECOVERY_READBACK",backupFlashBase+p);
        }
        log.note("RECOVERY_FULL_IMAGE_MATCH");
        return true;
    }
public:
    Recovery(Access& access,Log& logger):a(access),log(logger){}
    bool run(RecoveryMode mode,const uint8_t* verifiedImage) {
        if (!inspect()) return false;
        if (mode==RecoveryMode::Info) {
            uint32_t value=0;
            if (!read(0x40022020,value)) return false;
            log.value("RECOVERY_FLASH_WRP",value);
            if (!read(rccCtrl,value)) return false;
            log.value("RECOVERY_RCC_CTRL",value);
            return true;
        }
        if (!verifiedImage) return fail("RECOVERY_IMAGE_NOT_LOADED");
        bool ok=false;
        if (mode==RecoveryMode::Unlock) ok=removeRdp();
        else if (mode==RecoveryMode::Restore) ok=restore(verifiedImage);
        return lockController() && ok;
    }
};
}
