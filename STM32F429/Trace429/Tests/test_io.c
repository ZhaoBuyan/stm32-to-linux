#include "at_mux.h"
#include "inputs.h"
#include "model.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void encoder(void) {
    Encoder enc={0};
    Input ev={0};
    uint8_t path[]={0,1,0,1,3,2,0,2,3,1,0};
    for (unsigned i=0;i<sizeof(path);++i) {
        bool made=input_poll(&enc,path[i],false,i*2,&ev);
        assert(made==(i==6||i==10));
        if (made) assert(ev.key==TR_TURN && ev.step==(i==6?1:-1));
    }
    assert(!input_poll(&enc,0,true,80,&ev));
    assert(!input_poll(&enc,0,false,86,&ev));
    assert(!input_poll(&enc,0,true,90,&ev));
    assert(!input_poll(&enc,0,true,115,&ev));
    assert(!input_poll(&enc,0,false,160,&ev));
    assert(input_poll(&enc,0,false,185,&ev) && ev.key==TR_PRESS);
    assert(!input_poll(&enc,0,true,UINT32_MAX-200,&ev));
    assert(!input_poll(&enc,0,true,UINT32_MAX-175,&ev));
    assert(input_poll(&enc,0,true,1424,&ev) && ev.key==TR_HOLD);
    assert(!input_poll(&enc,0,true,2000,&ev));
    assert(!input_poll(&enc,0,false,2020,&ev));
    assert(!input_poll(&enc,0,false,2050,&ev));
}

static void climate(void) {
    uint16_t t[42]={65500,124};
    uint8_t data[]={68,3,21,5,97};
    for (unsigned k=0;k<40;k++) {
        bool bit=(data[k/8]&(1u<<(7-k%8)))!=0;
        t[k+2]=(uint16_t)(t[k+1]+(bit?120:76)+(int)(k%9)-4);
    }
    int16_t temp=0,rh=0;
    assert(dht_decode(t,&temp,&rh) && temp==215 && rh==683);
    t[41]-=43;
    assert(!dht_decode(t,&temp,&rh));
    t[41]+=43;t[21]=t[20]+2;
    assert(!dht_decode(t,&temp,&rh));
    t[0]=12;
    assert(!dht_decode(t,&temp,&rh));
}

static AtSignal feed(AtMux *m,const char *s) {
    AtSignal sig=AT_NONE;
    while (*s) {
        AtSignal seen=at_feed(m,(uint8_t)*s++);
        if (seen!=AT_NONE) {assert(sig==AT_NONE);sig=seen;}
    }
    return sig;
}
static void frame(AtMux *m,unsigned id,const char *s,size_t n) {
    char head[28];
    snprintf(head,sizeof(head),"\r\n+IPD,%u,%u:",id,(unsigned)n);
    assert(feed(m,head)==AT_NONE);
    for (size_t k=0;k<n;++k) assert(at_feed(m,(uint8_t)s[k])==AT_NONE);
    assert(!m->remaining);
}
static void at(void) {
    const char a[]="GET /api/events?order=3&start=0 HTTP/1.1\r\nHost: 192.168.4.1\r\nX: y\r\nSEND OK\r\n\r\n";
    const char b[]="GET / HTTP/1.0\r\n\r\n";
    for (size_t split=1;split<strlen(a);++split) {
        AtMux m={0};
        assert(feed(&m,"3,CONNECT\r\n0,CONNECT\r\n")==AT_NONE);
        frame(&m,3,a,split);
        assert(at_ready(&m)<0);
        frame(&m,0,b,strlen(b));
        frame(&m,3,a+split,strlen(a)-split);
        assert(at_ready(&m)==0 && !strcmp(m.link[0].url,"/"));
        m.link[0].served=true;
        assert(at_ready(&m)==3 && !strcmp(m.link[3].url,"/api/events?order=3&start=0"));
        assert(feed(&m,"3,CLOSED\r\n")==AT_NONE && at_ready(&m)<0);
        assert(feed(&m,"3,CONNECT\r\n")==AT_NONE && !m.link[3].closed);
        assert(feed(&m,"OK\r\n")==AT_OK && feed(&m,"> ")==AT_PROMPT);
        assert(feed(&m,"Recv 300 bytes\r\nSEND OK\r\n")==AT_SENT);
        assert(feed(&m,"SEND FAIL\r\n")==AT_FAILED && feed(&m,"ready\r\n")==AT_RESET);
    }
    AtMux m={0};
    const char post[]="POST / HTTP/1.1\r\n\r\n";
    frame(&m,4,post,strlen(post));
    assert(at_ready(&m)==4 && m.link[4].invalid && !strcmp(m.link[4].url,"/invalid"));
    at_release(&m,4);
    char large[260];memset(large,'A',sizeof(large));
    memcpy(large,"GET /",5);memcpy(large+240," HTTP/1.0\r\n\r\n",13);
    frame(&m,4,large,253);
    assert(m.link[4].invalid && at_ready(&m)==4);
    assert(feed(&m,"+IPD,8,9000:\r\n+IPD,0,65536:\r\n")==AT_NONE && m.remaining==0);
}
static void interval(void) {
    TrInterval s={0};
    model_interval(&s,10000,0);
    model_interval(&s,9900,0);
    model_interval(&s,30100,2);
    assert(s.min_us==9900 && s.max_us==30100 && s.mean_us==16666 && s.skipped==2);
    assert(s.intervals==3 && s.total_us==50000);
}
int main(void) {
    encoder();climate();at();interval();
    puts("PASS IO: encoder bounce/hold/wrap, DHT11 pulses, interleaved ESP-AT requests, timing statistics");
    return 0;
}
