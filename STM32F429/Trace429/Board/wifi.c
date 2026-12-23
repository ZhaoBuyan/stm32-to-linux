#include "terminal.h"
#include "board.h"
#include "at_mux.h"
#include "http.h"
#include <string.h>
#include <stdio.h>

static AtMux mux;
static HttpWriter writer;
static bool restarted;

static AtSignal take_byte(int c) {
    AtSignal result=at_feed(&mux,(uint8_t)c);
    if (result==AT_RESET) restarted=true;
    return result;
}

static bool expect(AtSignal wanted,uint32_t timeout) {
    uint32_t t=HAL_GetTick();
    do {
        int c=board_get(COM_WIFI);
        if (c<0) {vTaskDelay(1);continue;}
        AtSignal signal=take_byte(c);
        if (signal==wanted) return true;
        if (signal==AT_FAILED || signal==AT_RESET) return false;
    } while (HAL_GetTick()-t<timeout);
    return false;
}

static void drain(void) {
    for (unsigned i=0;i<4096;i++) {
        int c=board_get(COM_WIFI);
        if (c<0) break;
        (void)take_byte(c);
    }
}
static bool command(const char *s,AtSignal response,uint32_t timeout) {
    drain();
    if (restarted) return false;
    return board_send(COM_WIFI,s,strlen(s)) && expect(response,timeout);
}

static bool connect_ap(void) {
    char buf[108];
    memset(&mux,0,sizeof(mux));
    drain();
    restarted=false;
    if (!command("AT\r\n",AT_OK,800) || !command("ATE0\r\n",AT_OK,800)) return false;
    /* ESP32 ESP-AT, UART at 115200 8N1. Keep hotspot settings volatile. */
    if (!command("AT+SYSSTORE=0\r\n",AT_OK,1000)) return false;
    (void)command("AT+CIPSERVER=0,1\r\n",AT_OK,1100);
    if (!command("AT+CWMODE=2\r\n",AT_OK,4500)) return false;
    snprintf(buf,sizeof(buf),"AT+CWSAP=\"%s\",\"%s\",6,3,3,0\r\n",terminal_ssid(),terminal_password());
    if (!command(buf,AT_OK,5500)) return false;
    if (!command("AT+CIPAP=\"192.168.4.1\"\r\n",AT_OK,2500)) return false;
    if (!command("AT+CWDHCP=1,2\r\n",AT_OK,2000)) return false;
    if (!command("AT+CIPMODE=0\r\n",AT_OK,1100)) return false;
    (void)command("AT+CIPRECVMODE=0\r\n",AT_OK,1100);
    if (!command("AT+CIPDINFO=0\r\n",AT_OK,1100)) return false;
    if (!command("AT+CIPMUX=1\r\n",AT_OK,1100)) return false;
    if (!command("AT+CIPSERVER=1,80\r\n",AT_OK,2500)) return false;
    (void)command("AT+CIPSTO=15\r\n",AT_OK,1000);
    return !restarted;
}

static bool transmit(void *arg,const void *buf,size_t n) {
    unsigned id=*(unsigned *)arg;
    if (mux.link[id].closed || !n || n>sizeof(writer.buffer)) return false;
    char s[48];
    snprintf(s,sizeof(s),"AT+CIPSEND=%u,%u\r\n",id,(unsigned)n);
    if (!command(s,AT_PROMPT,1600)) return false;
    if (!board_send(COM_WIFI,buf,n)) return false;
    return expect(AT_SENT,4500);
}

void wifi_task(void *arg) {
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(1500));
    for (;;) {
        if (!connect_ap()) {
            terminal_device(DEV_WIFI,false);
            vTaskDelay(pdMS_TO_TICKS(5000));
            continue;
        }
        terminal_device(DEV_WIFI,true);
        uint32_t last=HAL_GetTick();
        unsigned failures=0;
        while (!restarted && failures<3) {
            drain();
            int ready=at_ready(&mux);
            if (ready>=0) {
                unsigned link=(unsigned)ready;
                AtLink *p=&mux.link[link];
                p->served=true;
                char path[AT_URL];
                memcpy(path,p->url,sizeof(path));
                terminal_loading(LOAD_NET,true);
                bool good=http_serve(&writer,terminal_service(),path,transmit,&link);
                if (!p->closed) {
                    char close[36];
                    snprintf(close,sizeof(close),"AT+CIPCLOSE=%u\r\n",link);
                    (void)command(close,AT_OK,1400);
                }
                terminal_loading(LOAD_NET,false);
                if (good) failures=0;
                else ++failures;
                at_release(&mux,link);
                last=HAL_GetTick();
            } else if (HAL_GetTick()-last>=12000u) {
                if (!command("AT\r\n",AT_OK,1000)) break;
                last=HAL_GetTick();
            }
            vTaskDelay(pdMS_TO_TICKS(2));
        }
        terminal_device(DEV_WIFI,false);
        vTaskDelay(pdMS_TO_TICKS(1800));
    }
}
