#pragma once
#include <stdint.h>

namespace swd {
// N32G432 bench backup geometry. No target flash/option-byte writes.
constexpr uint32_t backupFlashBase = 0x08000000;
constexpr uint32_t backupFlashSize = 0x20000;
constexpr uint32_t backupSize = 1024;
constexpr uint32_t backupScratch = 0x20004000;
constexpr uint32_t backupWords = backupSize / 4;
constexpr uint32_t dmaClockReg = 0x40021014;
constexpr uint32_t dmaFlags = 0x40020000;
constexpr uint32_t dmaClear = dmaFlags + 4;
constexpr uint32_t dmaChannel = dmaFlags + 8;

inline bool backupWriteAllowed(uint32_t a) {
    return !(a & 3) && (a == dmaClockReg || a == dmaClear ||
        (a >= dmaChannel && a <= dmaChannel + 16) ||
        (a >= backupScratch && a < backupScratch + backupSize));
}
inline bool backupOffsetValid(uint32_t offset) {
    return offset < backupFlashSize && !(offset & (backupSize - 1));
}
inline uint32_t backupCrc(const uint32_t* words) {
    uint32_t crc = 0xffffffff;
    for (unsigned i = 0; i < backupWords; ++i) {
        uint32_t w = words[i];
        for (unsigned j = 0; j < 32; ++j) {
            crc = (crc >> 1) ^ (0xedb88320u & (0u - ((crc ^ w) & 1u)));
            w >>= 1;
        }
    }
    return ~crc;
}

// Access implements private, restricted SWD reads/writes.
// Model tests exercise the same sequence without a device.
template<class Access, class Log> class Backup {
    Access& a;
    Log& log;
    uint32_t oldClock = 0, oldChannel[5] = {}, saved[backupWords], data[backupWords];
    bool clockChanged = false, channelTouched = false, scratchTouched = false;
    bool read(uint32_t addr, uint32_t& v) { return a.backupRead(addr, v); }
    bool write(uint32_t addr, uint32_t v) { return a.backupWrite(addr, v); }
    bool fail(const char* reason) { log.note(reason); return false; }

    bool disableChannel() {
        uint32_t v = 0;
        return write(dmaChannel, 0) && read(dmaChannel, v) && !(v & 1);
    }
    bool prepare() {
        uint32_t v = 0;
        if (!read(dmaClockReg, oldClock)) return false;
        if (!(oldClock & 1)) {
            clockChanged = true;
            if (!write(dmaClockReg, oldClock | 1u)) return false;
        }
        if (!read(dmaFlags, v)) return false;
        if (v) return fail("BACKUP_DMA_PENDING_FLAGS");
        for (unsigned i = 0; i < 8; ++i) {
            if (!read(dmaChannel + 20 * i, v)) return false;
            if (v & 1) return fail("BACKUP_DMA_CHANNEL_ACTIVE");
        }
        for (unsigned i = 0; i < 5; ++i)
            if (!read(dmaChannel + 4 * i, oldChannel[i])) return false;
        if (oldChannel[0] & 1) return fail("BACKUP_DMA_CHANNEL_ACTIVE");
        for (unsigned i = 0; i < backupWords; ++i)
            if (!read(backupScratch + 4 * i, saved[i])) return false;
        return true;
    }
    bool copy(uint32_t offset) {
        uint32_t v = 0;
        // Recheck idle state immediately before taking ownership of channel 1.
        if (!read(dmaFlags, v) || v) return fail("BACKUP_DMA_FLAGS_CHANGED");
        for (unsigned i = 0; i < 5; ++i) {
            if (!read(dmaChannel + 4 * i, v) || v != oldChannel[i])
                return fail("BACKUP_DMA_CONFIG_CHANGED");
        }
        channelTouched = true;
        if (!disableChannel() || !write(dmaClear, 0x0f) ||
            !write(dmaChannel + 4, backupWords) ||
            !write(dmaChannel + 8, backupFlashBase + offset) ||
            !write(dmaChannel + 12, backupScratch) ||
            !write(dmaChannel + 16, 0)) return false;
        // The reference board uses 32-bit incrementing memory-to-memory transfers.
        scratchTouched = true;
        if (!write(dmaChannel, 0x6ac1)) return false;
        for (unsigned attempt = 0; attempt < 64; ++attempt) {
            if (!read(dmaFlags, v)) return false;
            if (v & 8) return fail("BACKUP_DMA_TRANSFER_ERROR");
            uint32_t left = 0;
            if (!read(dmaChannel + 4, left)) return false;
            if ((v & 2) && !left) {
                if (!disableChannel()) return false;
                for (unsigned i = 0; i < backupWords; ++i)
                    if (!read(backupScratch + 4 * i, data[i])) return false;
                return true;
            }
        }
        return fail("BACKUP_DMA_TIMEOUT");
    }
    bool restore() {
        bool ok = true;
        if (channelTouched) {
            // Never restore scratch while the channel may still be writing.
            if (!disableChannel()) return fail("BACKUP_CLEANUP_CHANNEL_FAILED");
            if (scratchTouched) {
                for (unsigned i = 0; i < backupWords; ++i)
                    if (!write(backupScratch + 4 * i, saved[i])) ok = false;
                for (unsigned i = 0; i < backupWords; ++i) {
                    uint32_t v = 0;
                    if (!read(backupScratch + 4 * i, v) || v != saved[i]) ok = false;
                }
            }
            if (!write(dmaClear, 0x0f)) ok = false;
            for (unsigned i = 1; i < 5; ++i)
                if (!write(dmaChannel + i * 4, oldChannel[i])) ok = false;
            if (!write(dmaChannel, oldChannel[0])) ok = false;
            for (unsigned i = 0; i < 5; ++i) {
                uint32_t v = 0;
                if (!read(dmaChannel + 4 * i, v) || v != oldChannel[i]) ok = false;
            }
            uint32_t flags = 0;
            if (!read(dmaFlags, flags) || (flags & 0x0f)) ok = false;
        }
        if (clockChanged) {
            // Preserve all unrelated clock bits.
            uint32_t v = 0;
            bool idle = true;
            for (unsigned i = 0; i < 8; ++i) {
                if (!read(dmaChannel + 20 * i, v) || (v & 1)) idle = false;
            }
            if (idle) {
                if (!read(dmaClockReg, v) || !write(dmaClockReg, v & ~1u)) ok = false;
            } else ok = false;
        }
        if (!ok) log.note("BACKUP_CLEANUP_FAILED");
        return ok;
    }
public:
    Backup(Access& access, Log& logger):a(access),log(logger){}
    bool loopback() {
        if (!prepare()) return fail("LOOPBACK_PREPARE_FAILED");
        bool ok=true; uint32_t v=0;
        // Reserve the first 256 bytes as source, second half as destination.
        scratchTouched=true;
        for(unsigned i=0;i<64 && ok;++i)
            ok=write(backupScratch+4*i,0x5a3cc3a5u^(i*0x01010101u));
        if(ok) {
            channelTouched=true;
            ok=disableChannel() && write(dmaClear,0x0f) &&
               write(dmaChannel+4,64) && write(dmaChannel+8,backupScratch) &&
               write(dmaChannel+12,backupScratch+512) && write(dmaChannel+16,0);
        }
        if(ok) ok=write(dmaChannel,0x6ac1);
        bool complete=false;
        for(unsigned attempt=0;ok && attempt<64;++attempt) {
            uint32_t left=0;
            ok=read(dmaFlags,v) && read(dmaChannel+4,left) && !(v&8);
            if(ok && (v&2) && !left) {complete=true;break;}
        }
        ok=ok && complete && disableChannel();
        for(unsigned i=0;ok && i<64;++i)
            ok=read(backupScratch+512+4*i,v) &&
               v==(0x5a3cc3a5u^(i*0x01010101u));
        const bool clean=restore();
        if(!ok || !clean) return fail("DMA_LOOPBACK_FAILED");
        log.note("DMA_LOOPBACK_OK_SRAM_ONLY");
        return true;
    }
    bool run(uint32_t offset) {
        if (!backupOffsetValid(offset)) return fail("BACKUP_BAD_OFFSET");
        const bool copied = prepare() && copy(offset);
        const bool clean = restore();
        if (!copied || !clean) return false;
        log.value("BACKUP_BLOCK", backupFlashBase + offset);
        for (auto v : data) log.value("BACKUP_WORD", v);
        log.value("BACKUP_CRC", backupCrc(data));
        return true;
    }
};
}
