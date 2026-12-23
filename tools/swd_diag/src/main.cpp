#include <Arduino.h>
#include "swd.h"
#include "diagnostic.h"
#include <mbedtls/sha256.h>

constexpr int IO=8, CLK=10;
struct GpioBus {
    unsigned half;
    bool pullUp;
    bool cooperative=false;
    uint64_t preBits=0, postBits=0;
    unsigned samples=0;
    GpioBus(unsigned h, bool u):half(h),pullUp(u){}
    void begin() {
        pinMode(IO, INPUT);
        digitalWrite(CLK, HIGH); pinMode(CLK, OUTPUT);
    }
    void drive() { digitalWrite(IO,HIGH); pinMode(IO,OUTPUT); }
    void release() { pinMode(IO,pullUp?INPUT_PULLUP:INPUT_PULLDOWN); }
    void write(bool bit) {
        digitalWrite(CLK,LOW); digitalWrite(IO,bit);
        delayMicroseconds(half); digitalWrite(CLK,HIGH); delayMicroseconds(half);
    }
    bool read() {
        digitalWrite(CLK,LOW); delayMicroseconds(half);
        const bool pre=digitalRead(IO);
        digitalWrite(CLK,HIGH); delayMicroseconds(half);
        const bool post=digitalRead(IO);
        if(samples<64) {
            preBits|=uint64_t(pre)<<samples;
            postBits|=uint64_t(post)<<samples;
        }
        ++samples;
        if(cooperative && !(samples&4095u)) delay(1);
        return pre;
    }
    void stop() { pinMode(IO,INPUT); pinMode(CLK,INPUT); }
};
static void help() { Serial.println("SWD-DIAG v14 RECOVERY | GPIO8=SWDIO GPIO10=SWCLK | SELF (disconnected), PROBE, IDENT, STATUS, HARDWARE, PREFLIGHT, DMA STATUS, DMA LOOPBACK, DUMP <hex offset>, DUMPSLOW <hex offset>, SRAM <hex offset>, FLASH PREFLIGHT, RECOVERY INFO, RECOVERY LOAD, RECOVERY UNLOCK, RECOVERY RESTORE, PROGRAM LOAD <sha256>, PROGRAM WRITE, HELP"); }
static void self() {
    pinMode(CLK,INPUT); pinMode(IO,INPUT_PULLUP); delay(10); int up=digitalRead(IO);
    pinMode(IO,INPUT_PULLDOWN); delay(10); int down=digitalRead(IO); pinMode(IO,INPUT);
    Serial.printf("SELF GPIO8 pullup=%d pulldown=%d expected=1,0\n",up,down);
}
static void probe() {
    const swd::Mode modes[]={swd::Mode::LINE,swd::Mode::CLASSIC,swd::Mode::DORMANT};
    const char* names[]={"LINE","CLASSIC","DORMANT"};
    const unsigned halves[]={50,5};
    for(unsigned half:halves) for(unsigned m=0;m<3;++m) for(int up=1;up>=0;--up) {
        GpioBus b{half,bool(up)};
        b.begin(); auto r=swd::readId(b,modes[m]);
        Serial.printf("MODE=%s HALF_US=%u PULL=%s TRN=%u ACK=%u bits=%u%u%u",
            names[m],half,up?"UP":"DOWN",r.turnaround,r.ack,r.ack&1,(r.ack>>1)&1,(r.ack>>2)&1);
        if(r.ack==1) Serial.printf(" DPIDR=0x%08lX PARITY=%s",(unsigned long)r.id,r.parityOk?"OK":"BAD");
        Serial.printf(" ACK_POST=%u RAW_PRE=%010llX RAW_POST=%010llX N=%u",
            unsigned((b.postBits>>1)&7), (unsigned long long)b.preBits,
            (unsigned long long)b.postBits,b.samples);
        Serial.println(); delay(30);
    }
    Serial.println("DONE v14; both SWD pins high impedance");
}
struct DiagnosticLog {
    void value(const char* name,uint32_t d) { Serial.printf("%s=0x%08lX\n",name,(unsigned long)d); }
    void error(const char* name,swd::Status s) {
        const char* names[]={"OK","WAIT","FAULT","INVALID_ACK","PARITY"};
        Serial.printf("ERROR %s %s\n",name,names[unsigned(s)]);
    }
    void note(const char* name) { Serial.println(name); }
};
static void dmaLoopback() {
    GpioBus b{5,true}; DiagnosticLog log; b.cooperative=true; b.begin();
    swd::Diagnostic<GpioBus,DiagnosticLog> diag(b,log);
    const bool ok=diag.loopbackRun(); b.stop();
    Serial.println(ok?"DMA LOOPBACK DONE; pins high impedance":"DMA LOOPBACK STOP; pins high impedance");
}
static void dumpBlock(uint32_t offset, bool slow) {
    GpioBus b{slow ? 50u : 5u,true}; DiagnosticLog log;
    b.begin();
    swd::Diagnostic<GpioBus,DiagnosticLog> diagnostic(b,log);
    const bool ok=diagnostic.run(true,false,false,false,0,false,offset);
    b.stop();
    Serial.println(ok ? "DUMP DONE; pins high impedance" : "DUMP STOP; pins high impedance");
}
static uint8_t* recoveryImage=nullptr;
static const uint8_t recoverySha[32]={0xe0,0x4e,0x37,0xd9,0x08,0x13,0x45,0x53,0xb9,0x05,0xfc,0x10,0x53,0x44,0xbe,0x11,0x7a,0x23,0xf4,0x54,0x34,0x3e,0x9d,0x4c,0x8a,0x94,0x15,0x71,0x1b,0x9b,0xd9,0xc0};
static bool candidateReady=false;
static void clearRecoveryImage() {free(recoveryImage); recoveryImage=nullptr;candidateReady=false;}
static bool verifiedRecoveryImage() {
    uint8_t actual[32]={};
    return recoveryImage && mbedtls_sha256_ret(recoveryImage,swd::backupFlashSize,actual,0)==0 &&
        !memcmp(actual,recoverySha,sizeof(actual));
}
static void loadRecoveryImage() {
    clearRecoveryImage();
    recoveryImage=static_cast<uint8_t*>(malloc(swd::backupFlashSize));
    if(!recoveryImage) {Serial.println("RECOVERY LOAD STOP: insufficient ESP RAM"); return;}
    Serial.println("RECOVERY READY");
    Serial.setTimeout(8000);
    for(uint32_t off=0;off<swd::backupFlashSize;off+=1024) {
        if(Serial.readBytes(reinterpret_cast<char*>(recoveryImage+off),1024)!=1024) {
            clearRecoveryImage(); Serial.println("RECOVERY LOAD STOP: incomplete data"); return;
        }
        Serial.printf("RECOVERY RECEIVED=%lu\n",(unsigned long)(off+1024));
    }
    if(!verifiedRecoveryImage()) {
        clearRecoveryImage(); Serial.println("RECOVERY LOAD STOP: SHA256 mismatch"); return;
    }
    Serial.println("RECOVERY IMAGE VERIFIED");
}

static void clearCandidate() {candidateReady=false;clearRecoveryImage();}
static bool hexDigest(const char* src,uint8_t out[32]) {
    if(strlen(src)!=64) return false;
    for(unsigned i=0;i<32;++i) {
        unsigned value=0;
        for(unsigned j=0;j<2;++j) {
            char c=src[i*2+j];
            int d=(c>='0'&&c<='9')?c-'0':(c>='a'&&c<='f')?c-'a'+10:
                  (c>='A'&&c<='F')?c-'A'+10:-1;
            if(d<0) return false;
            value=(value<<4)|unsigned(d);
        }
        out[i]=uint8_t(value);
    }
    return true;
}
static void loadCandidate(const char* digestText) {
    uint8_t expected[32],actual[32];
    if(!verifiedRecoveryImage() || !hexDigest(digestText,expected)) {
        Serial.println("PROGRAM STOP: verified stock upload and SHA256 required");return;
    }
    uint8_t protectedBytes[64];
    if(mbedtls_sha256_ret(recoveryImage,0x2800,protectedBytes,0)!=0 ||
       mbedtls_sha256_ret(recoveryImage+0x1F800,0x800,protectedBytes+32,0)!=0) {
        clearCandidate();Serial.println("PROGRAM STOP: stock region hash failed");return;
    }
    candidateReady=false;
    Serial.println("PROGRAM READY");
    Serial.setTimeout(8000);
    for(uint32_t off=0;off<swd::backupFlashSize;off+=1024) {
        if(Serial.readBytes(reinterpret_cast<char*>(recoveryImage+off),1024)!=1024) {
            clearCandidate();Serial.println("PROGRAM STOP: incomplete data");return;
        }
        Serial.printf("PROGRAM RECEIVED=%lu\n",(unsigned long)(off+1024));
    }
    uint32_t sp=0,reset=0;
    memcpy(&sp,recoveryImage+0x2800,4);
    memcpy(&reset,recoveryImage+0x2804,4);
    uint8_t regions[64];
    const bool valid=mbedtls_sha256_ret(recoveryImage,swd::backupFlashSize,actual,0)==0 &&
        !memcmp(expected,actual,32) &&
        mbedtls_sha256_ret(recoveryImage,0x2800,regions,0)==0 &&
        mbedtls_sha256_ret(recoveryImage+0x1F800,0x800,regions+32,0)==0 &&
        !memcmp(regions,protectedBytes,64) &&
        sp>0x20000000u && sp<=0x20008000u && !(sp&7u) &&
        (reset&1u) && (reset&~1u)>=0x08002800u && (reset&~1u)<0x0801F800u &&
        !verifiedRecoveryImage();
    if(!valid) {clearCandidate();Serial.println("PROGRAM STOP: image validation failed");return;}
    candidateReady=true;
    Serial.println("PROGRAM IMAGE VERIFIED");
}
static void writeCandidate() {
    if(!candidateReady || !recoveryImage) {
        Serial.println("PROGRAM STOP: verified stock and candidate required");return;
    }
    GpioBus b{5,true};DiagnosticLog log;b.cooperative=true;b.begin();
    swd::Diagnostic<GpioBus,DiagnosticLog> diagnostic(b,log);
    const bool ok=diagnostic.run(true,false,false,false,0,false,0xffffffff,
                                  swd::RecoveryMode::Restore,recoveryImage);
    b.stop();clearCandidate();
    Serial.println(ok?"PROGRAM DONE; pins high impedance":"PROGRAM STOP; pins high impedance");
}

static void recover(swd::RecoveryMode mode) {
    if(mode!=swd::RecoveryMode::Info && !verifiedRecoveryImage()) {
        clearRecoveryImage(); Serial.println("RECOVERY STOP; image required"); return;
    }
    GpioBus b{5,true}; DiagnosticLog log;
    b.cooperative=true;
    b.begin();
    swd::Diagnostic<GpioBus,DiagnosticLog> diagnostic(b,log);
    const bool ok=diagnostic.run(true,false,false,false,0,false,0xffffffff,mode,recoveryImage);
    b.stop();
    clearRecoveryImage();
    Serial.println(ok ? "RECOVERY DONE; pins high impedance" : "RECOVERY STOP; pins high impedance");
}
static void identify(bool statusOnly=false, bool hardware=false, bool preflight=false, bool survey=false, uint32_t offset=0, bool dma=false) {
    GpioBus b{50,true}; DiagnosticLog log;
    b.begin();
    swd::Diagnostic<GpioBus,DiagnosticLog> diagnostic(b,log);
    const bool ok=diagnostic.run(statusOnly,hardware,preflight,survey,offset,dma);
    b.stop();
    Serial.println(dma?(ok?"DMA STATUS DONE; pins high impedance":"DMA STATUS STOP; pins high impedance"):survey?(ok?"SRAM DONE; pins high impedance":"SRAM STOP; pins high impedance"):preflight?(ok?"PREFLIGHT DONE; pins high impedance":"PREFLIGHT STOP; pins high impedance"):hardware?(ok?"HARDWARE DONE; pins high impedance":"HARDWARE STOP; pins high impedance"):statusOnly?(ok?"STATUS DONE; pins high impedance":"STATUS STOP; pins high impedance"):(ok?"IDENT DONE; pins high impedance":"IDENT STOP; pins high impedance"));
}
void setup() { pinMode(IO,INPUT); pinMode(CLK,INPUT); Serial.begin(115200); }
void loop() {
    static char line[96]; static unsigned n=0; static bool overflow=false;
    while(Serial.available()) {
        int c=Serial.read();
        if(c=='\r'||c=='\n') {
            if(n==0 && !overflow) continue;
            line[n]=0;
            if(!overflow && !strcmp(line,"SELF")) self();
            else if(!overflow && !strcmp(line,"PROBE")) probe();
            else if(!overflow && !strcmp(line,"IDENT")) identify();
            else if(!overflow && !strcmp(line,"STATUS")) identify(true);
            else if(!overflow && !strcmp(line,"RECOVERY INFO")) recover(swd::RecoveryMode::Info);
            else if(!overflow && !strcmp(line,"FLASH PREFLIGHT")) recover(swd::RecoveryMode::Info);
            else if(!overflow && !strcmp(line,"RECOVERY LOAD")) loadRecoveryImage();
            else if(!overflow && !strcmp(line,"RECOVERY UNLOCK")) recover(swd::RecoveryMode::Unlock);
            else if(!overflow && !strcmp(line,"RECOVERY RESTORE")) recover(swd::RecoveryMode::Restore);
            else if(!overflow && !strncmp(line,"PROGRAM LOAD ",13)) loadCandidate(line+13);
            else if(!overflow && !strcmp(line,"PROGRAM WRITE")) writeCandidate();



            else if(!overflow && !strcmp(line,"HARDWARE")) identify(true,true);
            else if(!overflow && !strcmp(line,"PREFLIGHT")) identify(true,false,true);
            else if(!overflow && !strcmp(line,"DMA STATUS")) identify(true,false,false,false,0,true);
            else if(!overflow && !strcmp(line,"DMA LOOPBACK")) dmaLoopback();
            else if(!overflow && (!strncmp(line,"DUMP ",5) || !strncmp(line,"DUMPSLOW ",9))) {
                const bool slow = line[4]=='S';
                const char* start=line+(slow?9:5);
                char* end=nullptr;
                unsigned long offset=strtoul(start,&end,16);
                if(end!=start && !*end && swd::backupOffsetValid(offset)) dumpBlock(offset,slow);
                else Serial.println("ERROR BACKUP OFFSET");
            }
            else if(!overflow && !strncmp(line,"SRAM ",5)) {
                char* end=nullptr;
                unsigned long offset=strtoul(line+5,&end,16);
                if(end!=line+5 && !*end && offset<0x8000 && !(offset&255)) identify(true,false,false,true,offset);
                else Serial.println("ERROR SRAM OFFSET");
            }
            else help();
            n=0; overflow=false;
        } else if(n<sizeof(line)-1) line[n++]=char(c);
        else overflow=true;
    }
    delay(1);
}
