#include "terminal.h"
#include "board.h"
#include "inputs.h"
#include "nmea.h"
#include "queue.h"
#include "semphr.h"
#include <stdio.h>
#include <string.h>

typedef struct { TrUid id; Input key; } Action;
typedef struct { uint8_t type; bool ok; const TrWave *wave; } Ack;
typedef struct { int16_t temp,rh; uint32_t valid_ms; bool valid; } Climate;
static QueueHandle_t raw_q,frame_q,control_q,actions_q,write_q,ack_q,status_q,catalog_q;
static SemaphoreHandle_t nor_lock;
static volatile uint32_t sequence;
static uint32_t last_irq;
static TaskHandle_t sample_handle;
static TrMachine machine;
static Journal journal;
static TrPerf perf;
static TrFix nav;
static Climate climate;
static uint32_t jedec;
static uint16_t devices,log_pages,log_bad;
static uint8_t log_blocked,display_page;
static volatile uint8_t busy_now,touched;
static char hotspot[16],password[13];

const char *terminal_ssid(void) { return hotspot; }
const char *terminal_password(void) { return password; }

void terminal_fault(void) {
    __disable_irq();
    board_outputs(true,false,false,false);
    for (;;) {__NOP();}
}

void terminal_device(uint16_t flag,bool up) {
    taskENTER_CRITICAL();
    if (up) devices|=flag;
    else devices&=(uint16_t)~flag;
    taskEXIT_CRITICAL();
}

void terminal_loading(uint8_t flag,bool on) {
    taskENTER_CRITICAL();
    if (on) {busy_now|=flag;touched|=flag;}
    else busy_now&=(uint8_t)~flag;
    taskEXIT_CRITICAL();
}

static bool status_read(void *ctx,TrStatus *s) {
    (void)ctx;
    return xQueuePeek(status_q,s,0)==pdTRUE;
}
static bool catalog_read(void *ctx,TrCatalog *out) {
    (void)ctx;
    return xQueuePeek(catalog_q,out,0)==pdTRUE;
}
/* Keep the shared NOR locked only for an actual transaction. In particular
 * never wait for a radio or phone while holding the SPI5 mutex. */
static bool read_event(void *ctx,uint32_t order,uint32_t id,TrEvent *out) {
    (void)ctx;
    if (xSemaphoreTake(nor_lock,pdMS_TO_TICKS(2500))!=pdTRUE) return false;
    bool ok=jr_event(&journal,order,id,out);
    xSemaphoreGive(nor_lock);
    return ok;
}
static bool read_wave(void *ctx,uint32_t order,uint32_t id,TrWave *out) {
    (void)ctx;
    if (xSemaphoreTake(nor_lock,pdMS_TO_TICKS(2500))!=pdTRUE) return false;
    bool ok=jr_wave(&journal,order,id,out);
    xSemaphoreGive(nor_lock);
    return ok;
}
static bool read_point(void *ctx,uint32_t order,unsigned i,TrPoint *out) {
    (void)ctx;
    if (xSemaphoreTake(nor_lock,pdMS_TO_TICKS(2500))!=pdTRUE) return false;
    bool ok=jr_point(&journal,order,i,out);
    xSemaphoreGive(nor_lock);
    return ok;
}
const TrService *terminal_service(void) {
    static const TrService service={NULL,status_read,catalog_read,read_event,read_wave,read_point};
    return &service;
}

static void publish_history(void) {
    TrCatalog cat={0};
    model_catalog(&journal,&cat);
    taskENTER_CRITICAL();
    log_bad=(uint16_t)journal.bad_pages;
    log_blocked=(uint8_t)journal.blocked;
    log_pages=cat.count?cat.entries[0].pages:0;
    taskEXIT_CRITICAL();
    xQueueOverwrite(catalog_q,&cat);
}

static bool enqueue_write(void *ctx,const TrWrite *item) {
    (void)ctx;
    return xQueueSend(write_q,item,0)==pdPASS;
}
static void store_task(void *arg) {
    (void)arg;
    TrWrite w;
    bool fault=false;
    for (;;) {
        if (xQueueReceive(write_q,&w,portMAX_DELAY)!=pdPASS) continue;
        xSemaphoreTake(nor_lock,portMAX_DELAY);
        if (w.kind==TR_WRITE_BEGIN) fault=false;
        if (fault&&(w.kind==TR_WRITE_CHECKPOINT||w.kind==TR_WRITE_FINISH))
            w.data.order.problems|=TR_PROBLEM_STORE;
        terminal_loading(LOAD_STORE,true);
        bool ok=jr_write(&journal,&w);
        terminal_loading(LOAD_STORE,false);
        if (!ok) {++perf.storage_errors;fault=true;}
        publish_history();
        xSemaphoreGive(nor_lock);
        Ack ack={w.kind,ok,w.kind==TR_WRITE_WAVE?w.data.wave:NULL};
        xQueueSend(ack_q,&ack,portMAX_DELAY);
    }
}

/* TIM2 runs from a 1 MHz counter with ARR=9999. Subtract its current phase
 * from TIM5 to estimate elapsed timer periods even after late IRQ service. */
void terminal_tick_isr(void) {
    if (!sample_handle) return;
    uint32_t t=board_us()-TIM2->CNT;
    uint32_t periods=sequence?((t-last_irq)+5000u)/10000u:1u;
    last_irq=t;
    sequence+=periods?periods:1u;
    BaseType_t wake=pdFALSE;
    vTaskNotifyGiveFromISR(sample_handle,&wake);
    portYIELD_FROM_ISR(wake);
}

static void sample_task(void *arg) {
    (void)arg;
    bool imu=imu_probe();
    vTaskDelay(pdMS_TO_TICKS(70));
    uint32_t last_time=0,last_seq=0,retry=HAL_GetTick();
    bool started=false;
    int16_t light=TR_NA;
    TrRaw r={0};
    if (!board_clock_start()) terminal_fault();
    for (;;) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        uint32_t n=sequence;
        if (started && n==last_seq) continue;
        uint32_t now=board_us();
        r.ms=HAL_GetTick();
        r.seq=n;
        r.gap_us=started?(now-last_time):0;
        uint32_t missed=started?n-last_seq-1u:0u;
        last_time=now;last_seq=n;
        taskENTER_CRITICAL();
        uint8_t load=(uint8_t)(touched|busy_now);
        touched=busy_now;
        r.fix=nav;
        Climate temp=climate;
        taskEXIT_CRITICAL();
        if (started) model_interval(&perf.load[load&3u],r.gap_us,missed);
        if (temp.valid && r.ms-temp.valid_ms<TR_SENSOR_TTL) {
            r.temp=temp.temp;r.rh=temp.rh;
        } else {r.temp=TR_NA;r.rh=TR_NA;}
        ++perf.attempts;
        if (!imu && r.ms-retry>=1000u) {
            retry=r.ms;
            imu=imu_probe();
        }
        if (imu) {
            r.acc=imu_sample();
            if (!tr_valid_acc(r.acc)) {imu=false;retry=r.ms;}
        } else r.acc=(TrAcc){TR_NA,TR_NA,TR_NA};
        if (!imu) ++perf.imu_errors;
        terminal_device(DEV_IMU,imu);
        if (!started || n%10u==0u) {
            light=light_sample();
            terminal_device(DEV_LIGHT,light!=TR_NA);
        }
        r.light=light;
        started=true;
        if (xQueueSend(raw_q,&r,0)!=pdPASS) ++perf.raw_lost;
    }
}

static void detect_task(void *arg) {
    (void)arg;
    TrDetector d={0};
    TrRaw raw;
    TrFrame f;
    TrControl ctl={0};
    for (;;) {
        if (xQueueReceive(raw_q,&raw,portMAX_DELAY)!=pdTRUE) continue;
        xQueuePeek(control_q,&ctl,0);
        tr_detect(&d,&ctl,&raw,&f);
        /* If the business owner falls behind, prefer back-pressure over
         * silently dropping an event edge. Sampling itself never blocks here. */
        if (xQueueSend(frame_q,&f,pdMS_TO_TICKS(20))!=pdPASS) ++perf.frame_lost;
    }
}

static void publish_status(const TrFrame *frame,uint32_t now) {
    TrStatus s={0};
    model_status(&s,&machine,frame,now);
    taskENTER_CRITICAL();
    s.devices=devices;
    s.perf=perf;
    s.log_used=log_pages;
    s.log_bad=log_bad;
    s.blocked=log_blocked;
    taskEXIT_CRITICAL();
    s.perf.uart_errors=board_uart_errors();
    s.heap_low=(uint32_t)xPortGetMinimumEverFreeHeapSize();
    s.stock=BOARD_STOCK;
    s.flash_jedec=jedec;
    xQueueOverwrite(status_q,&s);
}

static void action(const Action *a,uint32_t now) {
    if (a->id.n) {
        tr_card(&machine,&a->id,now);
        display_page=0;
    } else if (a->key.key==TR_PRESS && !machine.enrolling &&
               (machine.state==TR_MOVING || machine.state==TR_EMPTY ||
                machine.state==TR_SIGNED || machine.state==TR_RECOVER)) {
        display_page=(uint8_t)((display_page+1)%4);
    } else {
        display_page=0;
        tr_input(&machine,a->key.key,a->key.step,now);
    }
}

static void manage_task(void *arg) {
    (void)arg;
    TrFrame f={0};
    Ack ack;
    Action input;
    uint32_t published=0,run=0;
    for (;;) {
        bool have=xQueueReceive(frame_q,&f,pdMS_TO_TICKS(25))==pdPASS;
        uint32_t now=HAL_GetTick();
        uint8_t prior=machine.state;
        if (have) tr_frame(&machine,&f);
        bool dirty=false;
        while (xQueueReceive(ack_q,&ack,0)==pdPASS) {
            tr_ack(&machine,ack.type,ack.ok,ack.wave,now);
            dirty=true;
        }
        while (xQueueReceive(actions_q,&input,0)==pdPASS) {
            action(&input,now);
            dirty=true;
        }
        uint32_t active=machine.state==TR_MOVING?machine.run:0;
        if (run!=active) {
            TrControl c=tr_control(&machine);
            xQueueOverwrite(control_q,&c);
            run=active;
        }
        if (now-published>=100u || dirty || prior!=machine.state || (have&&(f.started||f.ended))) {
            publish_status(&f,now);
            published=now;
        }
    }
}

static void post_input(const Action *a) {
    if (xQueueSend(actions_q,a,0)!=pdPASS) {
        taskENTER_CRITICAL();
        ++perf.rejected_inputs;
        taskEXIT_CRITICAL();
    }
}

static void knob_task(void *arg) {
    (void)arg;
    Encoder enc={0};
    Action a={0};
    TickType_t last=xTaskGetTickCount();
    for (;;) {
        uint32_t io=GPIOE->IDR;
        uint8_t ab=(uint8_t)(((io&ENC_A_Pin)?2:0)|((io&ENC_B_Pin)?1:0));
        if (input_poll(&enc,ab,!(io&ENC_SW_Pin),HAL_GetTick(),&a.key)) post_input(&a);
        vTaskDelayUntil(&last,pdMS_TO_TICKS(2));
    }
}

static void card_task(void *arg) {
    (void)arg;
    TrCardFilter filter={0};
    Action a={0};
    for (;;) {
        if (reader_init()) {
            terminal_device(DEV_RFID,true);
            int failures=0;
            while (failures<5) {
                int res=reader_poll(&a.id);
                if (res>=0) {
                    failures=0;
                    if (tr_card_edge(&filter,res?&a.id:NULL,HAL_GetTick())) post_input(&a);
                } else ++failures;
                vTaskDelay(pdMS_TO_TICKS(70));
            }
        }
        terminal_device(DEV_RFID,false);
        vTaskDelay(pdMS_TO_TICKS(1200));
    }
}

static void climate_task(void *arg) {
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(1200));
    for (;;) {
        int16_t temp=0,rh=0;
        bool good=dht_read(&temp,&rh);
        taskENTER_CRITICAL();
        if (good) {
            climate.temp=temp;climate.rh=rh;
            climate.valid_ms=HAL_GetTick();climate.valid=true;
        } else if (HAL_GetTick()-climate.valid_ms>=TR_SENSOR_TTL) climate.valid=false;
        taskEXIT_CRITICAL();
        terminal_device(DEV_DHT,good);
        vTaskDelay(pdMS_TO_TICKS(2200));
    }
}

static void feedback_task(void *arg) {
    (void)arg;
    TrStatus s={0};
    TrCatalog cat={0};
    bool oled=false;
    uint32_t retry=HAL_GetTick()-4000u;
    for (;;) {
        if (!status_read(NULL,&s)) {vTaskDelay(25);continue;}
        catalog_read(NULL,&cat);
        uint32_t now=HAL_GetTick();
        bool bad=s.phase==TR_STORE_FAILED || !(s.devices&DEV_FLASH);
        bool in_transit=s.phase==TR_MOVING;
        bool beeping=s.alert && now%1000u<200u;
        board_outputs(s.alert||bad,!s.alert&&!bad&&(in_transit||s.phase==TR_SIGNED),
                      !s.alert&&!bad&&!in_transit&&s.phase!=TR_SIGNED,beeping);
        if (!oled && now-retry>=3000u) {oled=screen_init();retry=now;}
        if (oled) oled=screen_draw(&s,&cat,display_page,hotspot,password);
        terminal_device(DEV_SCREEN,oled);
        vTaskDelay(pdMS_TO_TICKS(95));
    }
}

static void debug_line(const char *s) {
    board_send(COM_DEBUG,s,strlen(s));
}

static void debug_command(TrGps *gps,const char *buf,uint32_t ms) {
    char text[184];
    if (!strncmp(buf,"REPLAY $",8)) {
        bool ok=gps_sentence(gps,buf+7,ms,true);
        debug_line(ok?"REPLAY accepted\r\n":"REPLAY invalid RMC/GGA\r\n");
    } else if (!strcmp(buf,"LIVE")) {
        gps_live(gps);
        debug_line("GPS live, awaiting fresh fix\r\n");
    } else if (!strcmp(buf,"NET")) {
        snprintf(text,sizeof(text),"AP %s  Password %s  http://192.168.4.1/\r\n",hotspot,password);
        debug_line(text);
    } else if (!strcmp(buf,"STAT")) {
        TrStatus s;
        if (!status_read(NULL,&s)) return;
        snprintf(text,sizeof(text),"TRACE %s phase=%u order=%lu dev=%02X NOR=%06lX errors=%lu replay=%u fix=%u\r\n",
                 BOARD_NAME,s.phase,(unsigned long)s.order.id,s.devices,(unsigned long)s.flash_jedec,
                 (unsigned long)s.perf.storage_errors,s.gps.replay,s.gps.valid);
        debug_line(text);
        for (unsigned k=0;k<4;k++) {
            TrInterval *p=s.perf.load+k;
            snprintf(text,sizeof(text),"load=%u n=%lu min_us=%lu avg_us=%lu max_us=%lu missed=%lu\r\n",k,
                     (unsigned long)p->intervals,(unsigned long)p->min_us,(unsigned long)p->mean_us,
                     (unsigned long)p->max_us,(unsigned long)p->skipped);
            debug_line(text);
        }
        snprintf(text,sizeof(text),"imu_errors=%lu raw_lost=%lu frame_lost=%lu uart_errors=%lu heap_min=%lu\r\n",
                 (unsigned long)s.perf.imu_errors,(unsigned long)s.perf.raw_lost,(unsigned long)s.perf.frame_lost,
                 (unsigned long)s.perf.uart_errors,(unsigned long)xPortGetMinimumEverFreeHeapSize());
        debug_line(text);
    } else debug_line("Commands: STAT | NET | REPLAY $...*hh | LIVE\r\n");
}

static void nav_task(void *arg) {
    (void)arg;
    TrGps gps={0};
    char line[2][TR_NMEA_MAX+10];
    unsigned n[2]={0};
    bool overflow[2]={false,false};
    debug_line("Trace429 " BOARD_NAME "   USART1 115200 8N1   STAT / NET / LIVE / REPLAY\r\n");
    uint32_t last=0;
    bool seen=false;
    for (;;) {
        for (unsigned port=0;port<2;++port) {
            for (unsigned b=0;b<240;++b) {
                int c=board_get(port);
                if (c<0) break;
                if (port==COM_GPS && c=='$') {n[port]=0;overflow[port]=false;}
                if (c=='\n'||c=='\r') {
                    if (n[port] && !overflow[port]) {
                        line[port][n[port]]=0;
                        if (port==COM_GPS) {
                            if (gps_sentence(&gps,line[port],HAL_GetTick(),false)) {
                                seen=true;
                                last=HAL_GetTick();
                            }
                        } else debug_command(&gps,line[port],HAL_GetTick());
                    }
                    overflow[port]=false;n[port]=0;
                } else if (n[port]<sizeof(line[port])-1) line[port][n[port]++]=(char)c;
                else overflow[port]=true;
            }
        }
        uint32_t now=HAL_GetTick();
        TrFix fix=gps_snapshot(&gps,now);
        taskENTER_CRITICAL();
        nav=fix;perf.gps_bad=gps.rejected;
        taskEXIT_CRITICAL();
        terminal_device(DEV_GPS,seen && now-last<4000u && !fix.replay);
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

static void create(TaskFunction_t entry,const char *name,uint16_t words,UBaseType_t priority,TaskHandle_t *handle) {
    if (xTaskCreate(entry,name,words,NULL,priority,handle)!=pdPASS) terminal_fault();
}

void terminal_run(void) {
    raw_q=xQueueCreate(24,sizeof(TrRaw));
    frame_q=xQueueCreate(12,sizeof(TrFrame));
    control_q=xQueueCreate(1,sizeof(TrControl));
    actions_q=xQueueCreate(20,sizeof(Action));
    write_q=xQueueCreate(32,sizeof(TrWrite));
    ack_q=xQueueCreate(36,sizeof(Ack));
    status_q=xQueueCreate(1,sizeof(TrStatus));
    catalog_q=xQueueCreate(1,sizeof(TrCatalog));
    nor_lock=xSemaphoreCreateMutex();
    if (!raw_q||!frame_q||!control_q||!actions_q||!write_q||!ack_q||!status_q||!catalog_q||!nor_lock)
        terminal_fault();
    JrIo io={0};
    bool ready=nor_open(&io,&jedec) && jr_mount(&journal,io);
    terminal_device(DEV_FLASH,ready);
    const JrSlot *active=jr_find(&journal,journal.active);
    tr_init(&machine,&journal.bindings,ready?journal.next_id:0,
            ready && active?&active->order:NULL,enqueue_write,NULL);
    publish_history();
    snprintf(hotspot,sizeof(hotspot),"T429-%04lX",(unsigned long)(HAL_GetUIDw0()&0xffffu));
    bool wifi_allowed=board_password(password);
    board_serial_start();
    create(store_task,"store",1152,22,NULL);
    create(manage_task,"orders",960,32,NULL);
    create(detect_task,"detector",736,36,NULL);
    create(nav_task,"gps",960,29,NULL);
    create(knob_task,"encoder",384,30,NULL);
    create(climate_task,"dht",416,26,NULL);
    create(card_task,"reader",512,25,NULL);
    create(feedback_task,"display",1152,18,NULL);
    if (wifi_allowed) create(wifi_task,"web",1728,16,NULL);
    create(sample_task,"imu",640,40,&sample_handle);
    vTaskDelete(NULL);
    for (;;) {}
}

