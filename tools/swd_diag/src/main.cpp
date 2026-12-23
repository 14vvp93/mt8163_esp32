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
static void help() { Serial.println("SWD-DIAG v13 RECOVERY | GPIO8=SWDIO GPIO10=SWCLK | SELF (disconnected), PROBE, IDENT, STATUS, HARDWARE, PREFLIGHT, DMA STATUS, DMA LOOPBACK, DUMP <hex offset>, DUMPSLOW <hex offset>, SRAM <hex offset>, FLASH PREFLIGHT, RECOVERY INFO, RECOVERY LOAD, RECOVERY UNLOCK, RECOVERY RESTORE, HELP"); }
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
    Serial.println("DONE v13; both SWD pins high impedance");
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
static void clearRecoveryImage() {free(recoveryImage); recoveryImage=nullptr;}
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
    static char line[24]; static unsigned n=0; static bool overflow=false;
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
