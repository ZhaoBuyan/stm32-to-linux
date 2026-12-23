#include "http.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define U(x) ((unsigned long)(x))
#define L(x) ((long)(x))
#define PAGE_ITEMS 12u
static void flush(HttpWriter *w) {
    if (w->ok && w->used) w->ok=w->send(w->arg,w->buffer,w->used);
    w->used=0;
}
static void bytes(HttpWriter *w,const void *buf,size_t n) {
    const uint8_t *p=(const uint8_t *)buf;
    while (w->ok && n) {
        size_t len=sizeof(w->buffer)-w->used;
        if (n<len) len=n;
        memcpy(w->buffer+w->used,p,len);
        w->used+=len;p+=len;n-=len;
        if (w->used==sizeof(w->buffer)) flush(w);
    }
}
static void put(HttpWriter *w,const char *s) { bytes(w,s,strlen(s)); }
static void format(HttpWriter *w,const char *fmt,...) {
    char tmp[288];
    va_list args;
    va_start(args,fmt);
    int n=vsnprintf(tmp,sizeof(tmp),fmt,args);
    va_end(args);
    if (n<0 || (size_t)n>=sizeof(tmp)) {w->ok=false;return;}
    bytes(w,tmp,(size_t)n);
}
static void header(HttpWriter *w,const char *code,const char *type,const char *file) {
    format(w,"HTTP/1.0 %s\r\nContent-Type: %s; charset=utf-8\r\n"
             "Cache-Control: no-store\r\nConnection: close\r\n"
             "X-Content-Type-Options: nosniff\r\n",code,type);
    if (file) format(w,"Content-Disposition: attachment; filename=\"%s\"\r\n",file);
    put(w,"\r\n");
}
static void json_response(HttpWriter *w) {header(w,"200 OK","application/json",NULL);}
static void bad(HttpWriter *w,const char *status,const char *reason) {
    header(w,status,"application/json",NULL);
    format(w,"{\"error\":\"%s\"}",reason);
}
static void fix(HttpWriter *w,TrFix f) {
    format(w,"{\"valid\":%u,\"replay\":%u,\"utc\":",f.valid,f.replay);
    if (f.timed) format(w,"%lu",U(f.utc));else put(w,"null");
    if (f.valid) format(w,",\"latE7\":%ld,\"lonE7\":%ld}",L(f.lat_e7),L(f.lon_e7));
    else put(w,",\"latE7\":null,\"lonE7\":null}");
}
static void csv_fix(HttpWriter *w,TrFix f) {
    if (f.timed) format(w,"%lu",U(f.utc));
    format(w,",%u,%u,",f.valid,f.replay);
    if (f.valid) format(w,"%ld,%ld",L(f.lat_e7),L(f.lon_e7));else put(w,",");
}
static void sensor(HttpWriter *w,int16_t value) {
    if (value==TR_NA) put(w,"null");
    else format(w,"%d",value);
}

static void summary(HttpWriter *w,const TrOrder *o) {
    format(w,"{\"id\":%lu,\"profile\":%u,\"signed\":%u,\"elapsed\":%lu,"
             "\"total\":%lu,\"counts\":[%lu,%lu,%lu,%lu,%lu],"
             "\"interruptions\":%u,\"problems\":%u,\"replay\":%u,",
             U(o->id),o->profile,o->signed_off,U(o->elapsed_ms),U(o->event_count),
             U(o->counts[0]),U(o->counts[1]),U(o->counts[2]),U(o->counts[3]),U(o->counts[4]),
             o->interruptions,o->problems,o->replay_used);
    format(w,"\"samples\":%lu,\"missed\":%lu,\"maxGapUs\":%lu,\"range\":",
           U(o->samples),U(o->missed),U(o->max_gap_us));
    if (o->has_environment) format(w,"[%d,%d,%d,%d]",o->min_temp,o->max_temp,o->min_rh,o->max_rh);
    else put(w,"null");
    const TrLimits *p=&o->limits;
    format(w,",\"limits\":[%u,%u,%u,%d,%d,%d,%d,%u],\"base\":[%d,%d,%d,%u],\"start\":",
           p->shock_mg,p->tilt_deg,p->tilt_seconds,p->temp_lo,p->temp_hi,p->rh_lo,p->rh_hi,
           p->light_delta,o->base.x,o->base.y,o->base.z,o->base_light);
    fix(w,o->departure);put(w,",\"last\":");fix(w,o->arrival);put(w,"}");
}

static void live(HttpWriter *w,const TrStatus *s) {
    const TrPerf *p=&s->perf;
    format(w,"{\"board\":\"%s\",\"phase\":%u,\"msg\":%u,\"ms\":%lu,\"countdown\":%lu,"
             "\"alarm\":%u,\"active\":%u,\"devices\":%u,\"bound\":%u,"
             "\"heapLow\":%lu,\"jedec\":%lu,\"pages\":%u,\"bad\":%u,\"blocked\":%u,\"fix\":",
           s->stock?"EBF":"RevB",s->phase,s->message,U(s->ms),U(s->countdown),
           s->alert,s->active,s->devices,s->bound,U(s->heap_low),U(s->flash_jedec),s->log_used,s->log_bad,s->blocked);
    fix(w,s->gps);
    put(w,",\"temp\":");sensor(w,s->temp);put(w,",\"rh\":");sensor(w,s->rh);
    put(w,",\"light\":");sensor(w,s->light);put(w,",\"tilt\":");sensor(w,s->tilt);
    put(w,",\"mg\":");sensor(w,s->magnitude);put(w,",\"order\":");summary(w,&s->order);
    format(w,",\"perf\":{\"tries\":%lu,\"imuErrors\":%lu,\"rawLost\":%lu,\"frameLost\":%lu,"
             "\"uartErrors\":%lu,\"gpsRejected\":%lu,\"storeErrors\":%lu,\"inputsLost\":%lu,\"load\":[",
            U(p->attempts),U(p->imu_errors),U(p->raw_lost),U(p->frame_lost),U(p->uart_errors),
            U(p->gps_bad),U(p->storage_errors),U(p->rejected_inputs));
    for (unsigned k=0;k<4;k++) {
        const TrInterval *a=&p->load[k];
        format(w,"%s[%lu,%lu,%lu,%lu,%lu]",k?",":"",U(a->intervals),U(a->min_us),
               U(a->mean_us),U(a->max_us),U(a->skipped));
    }
    put(w,"]}}");
}

static void diagnostics(HttpWriter *w,const TrStatus *s) {
    static const char *const groups[]={"idle","web","flash","web_and_flash"};
#if defined(TR_HOST)
    const char *source="simulation";
#else
    const char *source="firmware";
#endif
    header(w,"200 OK","text/csv","diagnostics.csv");
    put(w,"source,board,uptime_ms,order_id,phase,load,intervals,min_us,mean_us,max_us,skipped,"
          "imu_errors,raw_lost,frame_lost,uart_errors,storage_errors,heap_low_bytes,devices,"
          "utc_s,valid,replay,lat_e7,lon_e7\r\n");
    const TrPerf *p=&s->perf;
    for (unsigned i=0;i<4;i++) {
        const TrInterval *a=p->load+i;
        format(w,"%s,%s,%lu,%lu,%u,%s,%lu,",source,s->stock?"Stock":"RevB",U(s->ms),
               U(s->order.id),s->phase,groups[i],U(a->intervals));
        if (a->intervals) format(w,"%lu,%lu,%lu,%lu,",U(a->min_us),U(a->mean_us),U(a->max_us),U(a->skipped));
        else put(w,",,,,");
        format(w,"%lu,%lu,%lu,%lu,%lu,%lu,%u,",U(p->imu_errors),U(p->raw_lost),
               U(p->frame_lost),U(p->uart_errors),U(p->storage_errors),U(s->heap_low),s->devices);
        csv_fix(w,s->gps);
        put(w,"\r\n");
    }
}

static void orders(HttpWriter *w) {
    put(w,"[");
    for (unsigned i=0;i<w->catalog.count;++i) {
        TrHistory *h=w->catalog.entries+i;
        if (i) put(w,",");
        format(w,"{\"points\":%u,\"pages\":%u,\"bad\":%u,\"order\":",h->points,h->pages,h->bad);
        summary(w,&h->order);put(w,"}");
    }
    put(w,"]");
}

static const char *kind_name(uint8_t kind) {
    static const char *const names[]={"shock","tilt","temperature","humidity","light_change"};
    return kind<TR_KINDS?names[kind]:"unknown";
}
static void events(HttpWriter *w,const TrService *svc,TrHistory *hist,unsigned start,bool csv) {
    uint32_t order=hist->order.id;
    unsigned total=(unsigned)hist->order.event_count;
    if (csv) {
        header(w,"200 OK","text/csv","events.csv");
        put(w,"order_id,event_id,type,at_ms,duration_ms,peak,threshold,units,flags,utc_s,valid,replay,lat_e7,lon_e7,missing\r\n");
    } else {
        json_response(w);
        format(w,"{\"total\":%u,\"start\":%u,\"items\":[",total,start);
    }
    const char *units[]={"mg","deg","0.1C","0.1%RH","ADC"};
    unsigned end=csv||start+PAGE_ITEMS>total?total:start+PAGE_ITEMS;
    for (unsigned k=csv?0u:start;k<end&&w->ok;++k) {
        TrEvent e;
        if (!csv && k>start) put(w,",");
        if (!svc->event(svc->ctx,order,k+1,&e) || e.kind>=TR_KINDS) {
            if (csv) format(w,"%lu,%u,,,,,,,,,,,,,1\r\n",U(order),k+1);
            else format(w,"{\"id\":%u,\"missing\":1}",k+1);
            continue;
        }
        if (csv) {
            format(w,"%lu,%lu,%s,%lu,%lu,%d,%d,%s,%u,",U(order),U(e.id),kind_name(e.kind),
                   U(e.at_ms),U(e.duration_ms),e.peak,e.threshold,units[e.kind],e.flags);
            csv_fix(w,e.fix);
            put(w,",0\r\n");
        } else {
            format(w,"{\"id\":%lu,\"kind\":%u,\"at\":%lu,\"duration\":%lu,\"flags\":%u,"
                     "\"peak\":%d,\"threshold\":%d,\"fix\":",U(e.id),e.kind,U(e.at_ms),U(e.duration_ms),
                   e.flags,e.peak,e.threshold);
            fix(w,e.fix);put(w,"}");
        }
    }
    if (!csv) put(w,"]}");
}

static void track(HttpWriter *w,const TrService *svc,TrHistory *hist,unsigned start,bool csv) {
    unsigned n=hist->points;
    if (csv) {
        header(w,"200 OK","text/csv","positions.csv");
        put(w,"order_id,elapsed_ms,utc_s,valid,replay,lat_e7,lon_e7\r\n");
    } else {
        json_response(w);
        format(w,"{\"total\":%u,\"start\":%u,\"items\":[",n,start);
    }
    for (unsigned i=csv?0u:start;i<n&&(csv||i<start+PAGE_ITEMS)&&w->ok;i++) {
        TrPoint p;
        if (!csv && i>start) put(w,",");
        if (!svc->point(svc->ctx,hist->order.id,i,&p)) {
            if (!csv) put(w,"null");
            continue;
        }
        if (csv) {
            format(w,"%lu,%lu,",U(hist->order.id),U(p.elapsed_ms));
            csv_fix(w,p.fix);
            put(w,"\r\n");
        } else {
            format(w,"{\"at\":%lu,\"fix\":",U(p.elapsed_ms));fix(w,p.fix);put(w,"}");
        }
    }
    if (!csv) put(w,"]}");
}

static void wave(HttpWriter *w,bool csv) {
    const TrWave *v=&w->wave;
    if (csv) {
        header(w,"200 OK","text/csv","acceleration.csv");
        put(w,"order_id,event_id,offset_ms,x_mg,y_mg,z_mg,valid\r\n");
    } else {
        json_response(w);
        format(w,"{\"order\":%lu,\"event\":%lu,\"firstMs\":-1000,\"periodMs\":10,\"samples\":[",
               U(v->order),U(v->event));
    }
    for (unsigned i=0;i<TR_WAVE_LEN && w->ok;i++) {
        TrAcc a=v->samples[i];
        if (csv) {
            format(w,"%lu,%lu,%d,",U(v->order),U(v->event),((int)i-(int)TR_PRE)*(int)TR_SAMPLE_MS);
            if (tr_valid_acc(a)) format(w,"%d,%d,%d,1\r\n",a.x,a.y,a.z);
            else put(w,",,,0\r\n");
        } else {
            if (i) put(w,",");
            if (tr_valid_acc(a)) format(w,"[%d,%d,%d]",a.x,a.y,a.z);
            else put(w,"null");
        }
    }
    if (!csv) put(w,"]}");
}

static bool parameters(const char *query,uint32_t *order,uint32_t *id,uint32_t *start) {
    uint8_t seen=0;
    while (query && *query) {
        uint8_t key;
        if (!strncmp(query,"order=",6)) {key=1;query+=6;}
        else if (!strncmp(query,"event=",6)) {key=2;query+=6;}
        else if (!strncmp(query,"start=",6)) {key=4;query+=6;}
        else return false;
        if ((seen&key)||*query<'0'||*query>'9') return false;
        seen|=key;
        uint32_t v=0;
        do {
            uint32_t n=(uint32_t)(*query-'0');
            if (v>(UINT32_MAX-n)/10u) return false;
            v=v*10u+n;
            ++query;
        } while (*query>='0' && *query<='9');
        if (key==1) *order=v;
        else if (key==2) *id=v;
        else *start=v;
        if (*query) {
            if (*query!='&' || !query[1]) return false;
            ++query;
        }
    }
    return *start<=JR_MAX_POINTS;
}

static void route(HttpWriter *w,const TrService *svc,const char *url) {
    char path[48];
    const char *query=strchr(url,'?');
    size_t n=query?(size_t)(query-url):strlen(url);
    if (!n || n>=sizeof(path)) {bad(w,"400 Bad Request","path");return;}
    memcpy(path,url,n);path[n]=0;
    if (!strcmp(path,"/") || !strcmp(path,"/index.html")) {
        header(w,"200 OK","text/html",NULL);
        bytes(w,trace_html,trace_html_len);
        return;
    }
    if (!strcmp(path,"/favicon.ico")) {
        header(w,"204 No Content","text/plain",NULL);
        return;
    }
    uint32_t order=0,id=0,start=0;
    if (!parameters(query?query+1:NULL,&order,&id,&start)) {
        bad(w,"400 Bad Request","invalid parameters");return;
    }
    if (!strcmp(path,"/api/live") || !strcmp(path,"/diagnostics.csv")) {
        if (!svc->live(svc->ctx,&w->live)) {bad(w,"503 Busy","status busy");return;}
        if (path[1]=='d') diagnostics(w,&w->live);
        else {json_response(w);live(w,&w->live);}
        return;
    }
    if (!svc->catalog(svc->ctx,&w->catalog)) {bad(w,"503 Busy","storage busy");return;}
    if (!strcmp(path,"/api/orders")) {
        json_response(w);orders(w);return;
    }
    TrHistory *hist=NULL;
    for (unsigned i=0;i<w->catalog.count;i++)
        if (w->catalog.entries[i].order.id==order) hist=w->catalog.entries+i;
    if (!hist) {bad(w,"404 Not Found","no order");return;}
    if (!strcmp(path,"/api/events") || !strcmp(path,"/events.csv"))
        events(w,svc,hist,(unsigned)start,path[1]=='e');
    else if (!strcmp(path,"/api/track") || !strcmp(path,"/positions.csv"))
        track(w,svc,hist,(unsigned)start,path[1]=='p');
    else if (!strcmp(path,"/api/wave") || !strcmp(path,"/wave.csv")) {
        if (!svc->wave(svc->ctx,order,id,&w->wave)) {bad(w,"404 Not Found","no shock");return;}
        wave(w,path[1]=='w');
    } else bad(w,"404 Not Found","route");
}

bool http_serve(HttpWriter *w,const TrService *svc,const char *path,HttpSend sink,void *ctx) {
    w->send=sink;w->arg=ctx;w->used=0;w->ok=true;
    route(w,svc,path);
    flush(w);
    return w->ok;
}
