/* Exercise the MCU's actual HTTP generator and flash journal on a PC.
 * Only host builds contain the simulated cards, coordinates or data. */
#include "simulation.h"
#include "http.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

static HttpWriter writer;
static TrStatus snapshot;
static bool busy, missing;

static bool live(void *ctx,TrStatus *out) {
    (void)ctx;
    *out=snapshot;
    return !busy;
}
static bool catalog(void *ctx,TrCatalog *out) {
    model_catalog(ctx,out);
    return !busy;
}
static bool event(void *ctx,uint32_t order,uint32_t id,TrEvent *e) {
    return !(missing&&id==1) && jr_event(ctx,order,id,e);
}
static bool wave(void *ctx,uint32_t order,uint32_t id,TrWave *w) {
    return jr_wave(ctx,order,id,w);
}
static bool point(void *ctx,uint32_t order,unsigned id,TrPoint *p) {
    return jr_point(ctx,order,id,p);
}
static bool sink(void *ctx,const void *data,size_t n) {
    assert(n>0 && n<=sizeof(writer.buffer));
    return fwrite(data,1,n,(FILE *)ctx)==n;
}
static bool unplug(void *ctx,const void *data,size_t n) {
    (void)data;(void)n;
    ++*(int *)ctx;
    return false;
}

int main(int argc,char **argv) {
    if (argc<2) return 1;
#ifdef _WIN32
    _setmode(_fileno(stdout),_O_BINARY);
#endif
    TrService svc={&sim.journal,live,catalog,event,wave,point};
    sim_demo();
    model_status(&snapshot,&sim.machine,&sim.frame,sim.raw.ms);
    snapshot.gps=sim.raw.fix;
    snapshot.devices=0xff;
    snapshot.stock=true;
    snapshot.flash_jedec=0xef4019;
    snapshot.log_used=jr_find(&sim.journal,3)->used;
    /* No concurrent web or flash load is claimed by this host simulation. */
    snapshot.perf.attempts=sim.raw.seq-3;
    for (unsigned i=1;i<snapshot.perf.attempts;i++)
        model_interval(snapshot.perf.load,i==snapshot.perf.attempts-1?40000:10000,
                       i==snapshot.perf.attempts-1?3:0);
    if (argc>2) {
        busy=!strcmp(argv[2],"busy");
        missing=!strcmp(argv[2],"missing");
        if (!strcmp(argv[2],"invalid")) {
            snapshot.gps.valid=0;
            snapshot.gps.timed=0;
            snapshot.light=TR_NA;
            snapshot.rh=TR_NA;
        }
        if (!strcmp(argv[2],"empty")) sim_reset();
    }
    int calls=0;
    assert(!http_serve(&writer,&svc,"/",unplug,&calls) && calls==1);
    return http_serve(&writer,&svc,argv[1],sink,stdout)?0:1;
}
