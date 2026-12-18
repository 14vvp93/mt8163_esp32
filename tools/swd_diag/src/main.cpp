#include <Arduino.h>
#include "swd.h"

constexpr int IO=8, CLK=10;
struct GpioBus {
    unsigned half;
    bool pullUp;
    void begin() {
        pinMode(IO, INPUT);
        digitalWrite(CLK, LOW); pinMode(CLK, OUTPUT);
    }
    void drive() { digitalWrite(IO,HIGH); pinMode(IO,OUTPUT); }
    void release() { pinMode(IO,pullUp?INPUT_PULLUP:INPUT_PULLDOWN); }
    void write(bool bit) {
        digitalWrite(IO,bit); delayMicroseconds(half);
        digitalWrite(CLK,HIGH); delayMicroseconds(half);
        digitalWrite(CLK,LOW);
    }
    bool read() {
        delayMicroseconds(half); digitalWrite(CLK,HIGH);
        delayMicroseconds(half); bool b=digitalRead(IO);
        digitalWrite(CLK,LOW); return b;
    }
    void stop() { pinMode(IO,INPUT); digitalWrite(CLK,LOW); pinMode(CLK,INPUT); }
};
static void help() { Serial.println("SWD-DIAG v1 | GPIO8=SWDIO GPIO10=SWCLK | SELF (disconnected), PROBE, HELP"); }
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
        Serial.println(); delay(30);
    }
    Serial.println("DONE; both SWD pins high impedance");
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
            else help();
            n=0; overflow=false;
        } else if(n<sizeof(line)-1) line[n++]=char(c);
        else overflow=true;
    }
    delay(1);
}
