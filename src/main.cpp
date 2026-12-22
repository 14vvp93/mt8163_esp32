#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <driver/twai.h>
#include <esp_timer.h>
#include <atomic>
#include "capture.h"
#include "page.h"
#include "phone.h"
#include "stream.h"
#include <esp_system.h>

static WebServer server(80);
static Capture capture;
static Row rowSnapshot[Capture::ROWS];
// Keep legacy CSV scratch bounded; phone cursor accesses the full ring.
static constexpr size_t SNAPSHOT=1024;
static Frame logSnapshot[SNAPSHOT];
static uint32_t runId=0;
static int runRate=0;
static SemaphoreHandle_t lock;
static std::atomic<int> requested{0};
static std::atomic<int> profile{0};
static uint32_t rec=0,tec=0;
static int active=0; // guarded by lock
static esp_err_t lastError=ESP_OK;
static uint32_t missed=0, overrun=0, busErrors=0;
struct UsbFrame { Frame frame; uint32_t seq; uint16_t rate; };
static QueueHandle_t usbQueue;
static std::atomic<bool> usbLogging{false};
static std::atomic<uint32_t> usbDropped{0}, sequence{0};


// Keep physical CTX recessive; TWAI TX is routed to an unused, unwired GPIO.
// ESP32-S3 listen-only erratum can otherwise drive dominant bits.
static esp_err_t startCan(int rate) {
    twai_general_config_t g=TWAI_GENERAL_CONFIG_DEFAULT(GPIO_NUM_6,GPIO_NUM_5,TWAI_MODE_LISTEN_ONLY);
    g.tx_queue_len=0;
    g.rx_queue_len=512;
    twai_timing_config_t t125=TWAI_TIMING_CONFIG_125KBITS();
    // 80 MHz APB: BRP * total TQ = 640 for 125 kbit/s.
    switch(profile.load()) {
        case 1: t125.brp=32; t125.tseg_1=15; t125.tseg_2=4; break; // 80%
        case 2: t125.brp=40; t125.tseg_1=13; t125.tseg_2=2; break; // 87.5%
        default: t125.brp=40; t125.tseg_1=11; t125.tseg_2=4; break; // 75%
    }
    t125.sjw=1; t125.triple_sampling=false;
    twai_timing_config_t t500=TWAI_TIMING_CONFIG_500KBITS();
    twai_filter_config_t f=TWAI_FILTER_CONFIG_ACCEPT_ALL();
    esp_err_t e=twai_driver_install(&g,rate==125?&t125:&t500,&f);
    if(e!=ESP_OK) return e;
    e=twai_start();
    if(e!=ESP_OK) twai_driver_uninstall();
    return e;
}
static void canTask(void *) {
    int running=0, attempted=0;
    uint64_t nextStatus=0;
    for(;;) {
        int desired=requested.load();
        if(desired!=attempted) {
            esp_err_t e=ESP_OK;
            if(running) {
                e=twai_stop();
                if(e==ESP_OK) e=twai_driver_uninstall();
                running=0;
            }
            attempted=desired;
            if(e==ESP_OK && desired) {
                e=startCan(desired);
                if(e==ESP_OK) running=desired;
            }
            xSemaphoreTake(lock,portMAX_DELAY);
            active=running; lastError=e;
            if(running) {runId=esp_random()|1U;runRate=running;capture.clear();missed=overrun=busErrors=rec=tec=0;}
            xSemaphoreGive(lock);
        }
        if(!running) {vTaskDelay(pdMS_TO_TICKS(20));continue;}
        twai_message_t msg{};
        if(twai_receive(&msg,pdMS_TO_TICKS(10))==ESP_OK) {
            Frame f{};
            f.us=esp_timer_get_time(); f.id=msg.identifier;
            f.flags=(msg.extd?1:0)|(msg.rtr?2:0);
            f.dlc=msg.data_length_code;
            if(f.dlc>8) f.dlc=8;
            if(!msg.rtr) memcpy(f.data,msg.data,f.dlc);
            xSemaphoreTake(lock,portMAX_DELAY);
            capture.add(f);
            xSemaphoreGive(lock);
            uint32_t seq=++sequence;
            if(usbLogging.load()) {
                UsbFrame item{f,seq,static_cast<uint16_t>(running)};
                if(xQueueSend(usbQueue,&item,0)!=pdPASS) ++usbDropped;
            }
        }
        const uint64_t now=esp_timer_get_time();
        if(now>=nextStatus) {
            nextStatus=now+250000;
            twai_status_info_t s{};
            if(twai_get_status_info(&s)==ESP_OK) {
                xSemaphoreTake(lock,portMAX_DELAY);
                missed=s.rx_missed_count;overrun=s.rx_overrun_count;busErrors=s.bus_error_count;rec=s.rx_error_counter;tec=s.tx_error_counter;
                xSemaphoreGive(lock);
            }
        }
    }
}
static void hexData(char *out,const Frame &f) {
    const char *hex="0123456789ABCDEF";
    unsigned n=(f.flags&2)?0:f.dlc;
    for(unsigned i=0;i<n;++i){out[2*i]=hex[f.data[i]>>4];out[2*i+1]=hex[f.data[i]&15];}
    out[2*n]=0;
}
// Only this task writes USB. Slow/disconnected hosts cannot block CAN reception.
// The queue is bounded and every rejected frame increments the loss counter.
static void usbTask(void *) {
    char command[40]{}, line[160], data[17], batch[2048];
    size_t used=0, cmdLen=0;
    bool discard=false;
    uint64_t nextStatus=0;
    for(;;) {
        while(Serial.available()) {
            int c=Serial.read();
            if(c=='\r') continue;
            if(c=='\n') {
                command[cmdLen]=0;
                if(!discard) {
                    if(!strcmp(command,"LOG")) {usbLogging.store(true);nextStatus=0;}
                    else if(!strcmp(command,"END")) {usbLogging.store(false);}
                    else if(usbLogging.load()) {
                        if(!strcmp(command,"START 125")) requested.store(125);
                        else if(!strcmp(command,"START 500")) requested.store(500);
                        else if(!strcmp(command,"STOP")) requested.store(0);
                        else if(!strncmp(command,"MARK ",5)) {
                            char *end=nullptr;
                            unsigned long token=strtoul(command+5,&end,10);
                            if(end!=command+5 && *end==0) {
                                int n=snprintf(line,sizeof(line),"M,%llu,%lu\n",(unsigned long long)esp_timer_get_time(),token);
                                Serial.write((const uint8_t*)line,n);
                            }
                        }
                    }
                }
                cmdLen=0;discard=false;
            } else if(c>=32 && c<=126 && cmdLen<sizeof(command)-1) command[cmdLen++]=c;
            else discard=true;
        }
        if(!usbLogging.load()) {
            UsbFrame unused;
            while(xQueueReceive(usbQueue,&unused,0)==pdPASS){}
            vTaskDelay(pdMS_TO_TICKS(10));continue;
        }
        used=0;
        UsbFrame item;
        unsigned packed=0;
        while(used<sizeof(batch)-sizeof(line) && xQueueReceive(usbQueue,&item,0)==pdPASS) {
            const Frame &f=item.frame;hexData(data,f);
            int n=snprintf(line,sizeof(line),"F,%llu,%lu,%u,%lX,%u,%u,%s\n",
                (unsigned long long)f.us,(unsigned long)item.seq,item.rate,(unsigned long)f.id,f.flags,f.dlc,data);
            memcpy(batch+used,line,n);used+=n;++packed;
        }
        if(used && Serial.write((const uint8_t*)batch,used)!=used) {
            // Conservative: a partial batch may contain valid lines. Sequence gaps are exact.
            usbDropped.fetch_add(packed);
            Serial.write((uint8_t)'\n');
        }
        uint64_t now=esp_timer_get_time();
        if(now>=nextStatus) {
            nextStatus=now+1000000;
            xSemaphoreTake(lock,portMAX_DELAY);
            int rate=active,err=lastError;
            uint32_t m=missed,o=overrun,b=busErrors;
            xSemaphoreGive(lock);
            int n=snprintf(line,sizeof(line),"S,%llu,%lu,%d,%lu,%lu,%lu,%lu,%d,%u\n",
                (unsigned long long)now,(unsigned long)sequence.load(),rate,
                (unsigned long)usbDropped.load(),(unsigned long)m,(unsigned long)o,
                (unsigned long)b,err,(unsigned)uxQueueMessagesWaiting(usbQueue));
            Serial.write((const uint8_t*)line,n);
        }
        if(!used) vTaskDelay(pdMS_TO_TICKS(2));
        else vTaskDelay(1);
    }
}
static void status() {
    xSemaphoreTake(lock,portMAX_DELAY);
    size_t n=capture.rowCount,logs=capture.logCount;
    memcpy(rowSnapshot,capture.rows,n*sizeof(Row));
    for(size_t i=0;i<n;++i) capture.rows[i].changed=0;
    uint64_t received=capture.received, overwritten=capture.overwritten,untracked=capture.untracked;
    int speed=active,e=lastError;
    uint32_t m=missed,o=overrun,b=busErrors;
    xSemaphoreGive(lock);
    String json; json.reserve(44000);
    char buf[320];
    snprintf(buf,sizeof(buf),"{\"active\":%d,\"requested\":%d,\"error\":%d,\"received\":%llu,\"logged\":%u,\"overwritten\":%llu,\"untracked\":%llu,\"missed\":%u,\"overrun\":%u,\"busErrors\":%u,\"rows\":[",speed,requested.load(),e,(unsigned long long)received,(unsigned)logs,(unsigned long long)overwritten,(unsigned long long)untracked,(unsigned)m,(unsigned)o,(unsigned)b);
    json+=buf;
    for(size_t i=0;i<n;++i){
        const Row &r=rowSnapshot[i];char data[17];hexData(data,r.frame);
        snprintf(buf,sizeof(buf),"%s{\"id\":%u,\"flags\":%u,\"dlc\":%u,\"data\":\"%s\",\"count\":%u,\"period\":%u,\"changed\":%u}",i?",":"",(unsigned)r.frame.id,r.frame.flags,r.frame.dlc,data,(unsigned)r.count,(unsigned)r.period,r.changed);
        json+=buf;
    }
    json+="]}";
    server.send(200,"application/json",json);
}
static void csv() {
    xSemaphoreTake(lock,portMAX_DELAY);
    size_t n=capture.logCount<SNAPSHOT?capture.logCount:SNAPSHOT;
    capture.copyLog(logSnapshot,SNAPSHOT);
    xSemaphoreGive(lock);
    server.sendHeader("Content-Disposition","attachment; filename=can-capture.csv");
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200,"text/csv","");
    server.sendContent("timestamp_us,id_hex,extended,rtr,dlc,data_hex\r\n");
    char buf[100],data[17];
    String chunk;chunk.reserve(1500);
    for(size_t i=0;i<n;++i){
        const Frame &f=logSnapshot[i];hexData(data,f);
        snprintf(buf,sizeof(buf),"%llu,%lX,%u,%u,%u,%s\r\n",(unsigned long long)f.us,(unsigned long)f.id,f.flags&1,!!(f.flags&2),f.dlc,data);
        chunk+=buf;
        if(chunk.length()>1000){server.sendContent(chunk);chunk="";}
    }
    if(chunk.length()) server.sendContent(chunk);
    server.sendContent("");
}
static void frames() {
    uint32_t run=strtoul(server.arg("run").c_str(),nullptr,10);
    uint64_t cursor=strtoull(server.arg("from").c_str(),nullptr,10);
    // WebServer serializes handlers. Reuse the CSV scratch buffer, never the live ring.
    static_assert(sizeof(logSnapshot)>=Phone::HEADER+Phone::LIMIT*Phone::STRIDE,"scratch size");
    uint8_t *out=reinterpret_cast<uint8_t*>(logSnapshot);
    xSemaphoreTake(lock,portMAX_DELAY);
    size_t n=Phone::pack(out,capture,run==runId?cursor:0,runId,runRate,active,
                         lastError,missed,overrun,busErrors);
    xSemaphoreGive(lock);
    server.sendHeader("Cache-Control","no-store");
    server.setContentLength(n);
    server.send(200,"application/octet-stream","");
    server.client().write(out,n);
}
void setup() {
    digitalWrite(4,HIGH);
    pinMode(4,OUTPUT);
    digitalWrite(4,HIGH);
    Serial.begin(115200);
    Serial.setTxTimeoutMs(20);
    lock=xSemaphoreCreateMutex();
    usbQueue=xQueueCreate(1024,sizeof(UsbFrame));
    if(!lock || !usbQueue) return;
    if(xTaskCreate(usbTask,"usb-log",4096,nullptr,2,nullptr)!=pdPASS) return;
    if(xTaskCreate(canTask,"can-rx",4096,nullptr,3,nullptr)!=pdPASS) return;
    WiFi.mode(WIFI_AP);
    if(!WiFi.softAP("Mazda-CAN","mazda-sniffer")) return;
    server.on("/",HTTP_GET,[]{server.sendHeader("Cache-Control","no-store");server.send_P(200,"text/html",PHONE_PAGE);});
    server.on("/api/frames",HTTP_GET,frames);
    server.on("/monitor",HTTP_GET,[]{server.send_P(200,"text/html",PAGE);});
    server.on("/api/status",HTTP_GET,status);
    server.on("/api/diag",HTTP_GET,[]{
        xSemaphoreTake(lock,portMAX_DELAY);
        String json=String("{\"version\":\"msdiag-1\",\"profile\":")+profile.load()+",\"rec\":"+rec+",\"tec\":"+tec+"}";
        xSemaphoreGive(lock);
        server.send(200,"application/json",json);
    });
    server.on("/api/mode",HTTP_POST,[]{
        String mode=server.arg("rate");
        if(mode!="0"&&mode!="125"&&mode!="500"){server.send(400,"text/plain","Invalid rate");return;}
        if(server.hasArg("profile")) {
            String p=server.arg("profile");
            if(p!="0"&&p!="1"&&p!="2"){server.send(400,"text/plain","Invalid profile");return;}
            xSemaphoreTake(lock,portMAX_DELAY);
            bool stopped=!active&&!requested.load();
            if(stopped) profile.store(p.toInt());
            xSemaphoreGive(lock);
            if(!stopped){server.send(409,"text/plain","Stop first");return;}
        }
        requested.store(mode.toInt());
        server.send(202,"text/plain","Mode requested");
    });
    server.on("/api/csv",HTTP_GET,csv);
    server.begin();
}
void loop() {server.handleClient();delay(2);}
