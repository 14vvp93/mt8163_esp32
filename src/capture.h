#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

struct Frame {
    uint64_t us;
    uint32_t id;
    uint8_t dlc, flags, data[8]; // bit 0 extended, bit 1 RTR
};
struct Row {
    Frame frame;
    uint32_t count, period;
    uint8_t changed;
};
struct Capture {
    static constexpr size_t ROWS=256, LOG=4096;
    Row rows[ROWS]{};
    Frame log[LOG]{};
    size_t rowCount=0, next=0, logCount=0;
    uint64_t received=0, overwritten=0, untracked=0;
    void clear() {
        rowCount=next=logCount=0;
        received=overwritten=untracked=0;
    }
    void add(const Frame &f) {
        ++received;
        log[next]=f;
        next=(next+1)%LOG;
        if(logCount<LOG) ++logCount; else ++overwritten;
        for(size_t i=0;i<rowCount;++i) {
            Row &r=rows[i];
            if(r.frame.id!=f.id || r.frame.flags!=f.flags) continue;
            // Accumulate changes until the web snapshot consumes them.
            for(unsigned j=0;j<8;++j) {
                bool a=!(r.frame.flags&2) && j<r.frame.dlc;
                bool b=!(f.flags&2) && j<f.dlc;
                if(a!=b || (a&&b&&r.frame.data[j]!=f.data[j])) r.changed|=1u<<j;
            }
            uint64_t dt=f.us-r.frame.us;
            r.period=dt>UINT32_MAX?UINT32_MAX:static_cast<uint32_t>(dt);
            r.frame=f;
            ++r.count;
            return;
        }
        if(rowCount==ROWS) { ++untracked; return; }
        rows[rowCount++]={f,1,0,0};
    }
    void copyLog(Frame *out, size_t limit=LOG) const {
        const size_t count=logCount<limit?logCount:limit;
        size_t start=(next+LOG-count)%LOG;
        for(size_t i=0;i<count;++i) out[i]=log[(start+i)%LOG];
    }
};
