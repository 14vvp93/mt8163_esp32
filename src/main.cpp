#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <driver/gpio.h>
#include <driver/usb_serial_jtag.h>
#include <esp_task_wdt.h>
#include <cstdio>
#include <cstdlib>
#include <driver/pulse_cnt.h>
#include <driver/rmt_rx.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <atomic>
static std::atomic<unsigned> short2{0}, short8{0}, glitches{0}, samples{0};
static QueueHandle_t rmtDone;
static bool IRAM_ATTR rmtCallback(rmt_channel_handle_t, const rmt_rx_done_event_data_t *e, void *) {
    BaseType_t wake=pdFALSE; size_t n=e->num_symbols; xQueueSendFromISR(rmtDone,&n,&wake); return wake==pdTRUE;
}
static void rmtTask(void *) {
    rmt_channel_handle_t ch=nullptr; rmt_rx_channel_config_t c{};
    c.gpio_num=GPIO_NUM_5; c.clk_src=RMT_CLK_SRC_DEFAULT; c.resolution_hz=10000000; c.mem_block_symbols=64;
    rmtDone=xQueueCreate(1,sizeof(size_t));
    if(!rmtDone || rmt_new_rx_channel(&c,&ch)!=ESP_OK) {vTaskDelete(nullptr);return;}
    rmt_rx_event_callbacks_t cb{}; cb.on_recv_done=rmtCallback;
    if(rmt_rx_register_event_callbacks(ch,&cb,nullptr)!=ESP_OK || rmt_enable(ch)!=ESP_OK) {vTaskDelete(nullptr);return;}
    static rmt_symbol_word_t buf[64]; rmt_receive_config_t cfg{}; cfg.signal_range_min_ns=100; cfg.signal_range_max_ns=120000;
    for(;;) {
        if(rmt_receive(ch,buf,sizeof(buf),&cfg)!=ESP_OK){vTaskDelay(pdMS_TO_TICKS(100));continue;}
        size_t n=0; if(xQueueReceive(rmtDone,&n,pdMS_TO_TICKS(250))!=pdPASS){rmt_disable(ch);xQueueReset(rmtDone);rmt_enable(ch);continue;}
        for(size_t i=0;i<n && i<64;i++) {unsigned d[2]={buf[i].duration0,buf[i].duration1}; for(unsigned t:d){if(!t)continue; ++samples; if(t<15)++glitches; if(t>=17&&t<=23)++short2; if(t>=72&&t<=88)++short8;}}
        vTaskDelay(pdMS_TO_TICKS(20)+1);
    }
}
static pcnt_unit_handle_t pulseUnit=nullptr;
static void initPulse() {
    pcnt_unit_config_t u{}; u.low_limit=-30000; u.high_limit=30000;
    if(pcnt_new_unit(&u,&pulseUnit)!=ESP_OK) return;
    pcnt_chan_config_t c{}; c.edge_gpio_num=5; c.level_gpio_num=-1;
    pcnt_channel_handle_t ch=nullptr;
    if(pcnt_new_channel(pulseUnit,&c,&ch)!=ESP_OK) {pulseUnit=nullptr;return;}
    pcnt_channel_set_edge_action(ch,PCNT_CHANNEL_EDGE_ACTION_INCREASE,PCNT_CHANNEL_EDGE_ACTION_HOLD);
    pcnt_unit_enable(pulseUnit); pcnt_unit_clear_count(pulseUnit); pcnt_unit_start(pulseUnit);
}
static size_t usbWrite(const uint8_t *p,size_t n) {
    int k=usb_serial_jtag_write_bytes(p,n,pdMS_TO_TICKS(20));
    return k>0?size_t(k):0;
}

#include <driver/twai.h>
#include <esp_timer.h>
#include <atomic>
#include "capture.h"
#include <esp_system.h>
#include <esp_intr_alloc.h>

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
    g.intr_flags=ESP_INTR_FLAG_LEVEL1;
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
    esp_task_wdt_add(nullptr);
    int running=0, attempted=0;
    uint64_t nextStatus=0;
    for(;;) {
        esp_task_wdt_reset();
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
            if(running) {missed=overrun=busErrors=rec=tec=0;}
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
        uint8_t byte;
        while(usb_serial_jtag_read_bytes(&byte,1,0)==1) {
            int c=byte;
            if(c=='\r') continue;
            if(c=='\n') {
                command[cmdLen]=0;
                if(!discard) {
                    if(!strcmp(command,"LOG")) {usbLogging.store(true);nextStatus=0;}
                    else if(!strcmp(command,"END")) {requested.store(0);usbLogging.store(false);}
                    else if(usbLogging.load()) {
                        if(!strcmp(command,"START 125")) requested.store(125);
                        else if(!strcmp(command,"START 500")) requested.store(500);
                        else if(!strcmp(command,"STOP")) requested.store(0);
                        else if(!strncmp(command,"MARK ",5)) {
                            char *end=nullptr;
                            unsigned long token=strtoul(command+5,&end,10);
                            if(end!=command+5 && *end==0) {
                                int n=snprintf(line,sizeof(line),"M,%llu,%lu\n",(unsigned long long)esp_timer_get_time(),token);
                                usbWrite((const uint8_t*)line,n);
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
        if(used && usbWrite((const uint8_t*)batch,used)!=used) {
            // Conservative: a partial batch may contain valid lines. Sequence gaps are exact.
            usbDropped.fetch_add(packed);
            usbWrite((const uint8_t*)"\n",1);
        }
        uint64_t now=esp_timer_get_time();
        if(now>=nextStatus) {
            nextStatus=now+1000000;
            xSemaphoreTake(lock,portMAX_DELAY);
            int rate=active,err=lastError;
            uint32_t m=missed,o=overrun,b=busErrors,rx=rec,tx=tec;
            xSemaphoreGive(lock);
            int n=snprintf(line,sizeof(line),"S,%llu,%lu,%d,%lu,%lu,%lu,%lu,%d,%u\n",
                (unsigned long long)now,(unsigned long)sequence.load(),rate,
                (unsigned long)usbDropped.load(),(unsigned long)m,(unsigned long)o,
                (unsigned long)b,err,(unsigned)uxQueueMessagesWaiting(usbQueue));
            usbWrite((const uint8_t*)line,n);
            int edges=-1;
            if(pulseUnit && pcnt_unit_get_count(pulseUnit,&edges)==ESP_OK) pcnt_unit_clear_count(pulseUnit);
            n=snprintf(line,sizeof(line),"D,%llu,%u,%u,%d,%d\n",(unsigned long long)now,(unsigned)rx,(unsigned)tx,edges,gpio_get_level(GPIO_NUM_5));
            usbWrite((const uint8_t*)line,n);
            n=snprintf(line,sizeof(line),"R,%llu,%u,%u,%u,%u\n",(unsigned long long)now,samples.exchange(0),short2.exchange(0),short8.exchange(0),glitches.exchange(0));
            usbWrite((const uint8_t*)line,n);
        }
        if(!used) vTaskDelay(1);
        else vTaskDelay(1);
    }
}
extern "C" void app_main() {
    gpio_set_level(GPIO_NUM_4,1);
    gpio_set_direction(GPIO_NUM_4,GPIO_MODE_OUTPUT);
    usb_serial_jtag_driver_config_t usb{};
    usb.rx_buffer_size=1024; usb.tx_buffer_size=8192;
    if(usb_serial_jtag_driver_install(&usb)!=ESP_OK) return;
    initPulse();
    xTaskCreatePinnedToCore(rmtTask,"rmt-rx",4096,nullptr,1,nullptr,0);
    esp_task_wdt_config_t wd{}; wd.timeout_ms=5000; wd.idle_core_mask=3; wd.trigger_panic=true;
    if(esp_task_wdt_init(&wd)==ESP_ERR_INVALID_STATE) esp_task_wdt_reconfigure(&wd);
    lock=xSemaphoreCreateMutex();
    usbQueue=xQueueCreate(4096,sizeof(UsbFrame));
    if(!lock || !usbQueue) return;
    if(xTaskCreatePinnedToCore(usbTask,"usb-log",4096,nullptr,2,nullptr,0)!=pdPASS) return;
    if(xTaskCreatePinnedToCore(canTask,"can-rx",4096,nullptr,3,nullptr,1)!=pdPASS) return;
}

