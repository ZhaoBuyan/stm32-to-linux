#include "trace.h"
#include <string.h>

/* Samples are indexed by the hardware timer sequence, not arrival order.
 * Missing slots, including either end of a truncated recording, stay TR_NA. */
void tr_capture_start(TrMachine *t,uint32_t id,uint32_t center) {
    TrCapture *c=&t->capture;
    unsigned k=0;
    while (k<TR_CAPTURE_SLOTS && c->used[k]) ++k;
    if (k==TR_CAPTURE_SLOTS) {
        t->order.problems|=TR_PROBLEM_CAPTURE;
        return;
    }
    TrWave *w=&c->wave[k];
    w->center=center;
    w->order=t->order.id;
    w->event=id;
    TrAcc na={TR_NA,TR_NA,TR_NA};
    for (unsigned j=0;j<TR_WAVE_LEN;++j) w->samples[j]=na;
    for (unsigned j=0;j<c->count;++j) {
        uint32_t before=center-c->seq[j];
        if (before>=1 && before<=TR_PRE) w->samples[TR_PRE-before]=c->history[j];
    }
    c->used[k]=1;
}

static void submit(TrMachine *t,unsigned k) {
    TrCapture *c=&t->capture;
    TrWrite w={0};
    w.kind=TR_WRITE_WAVE;
    w.order=t->order.id;
    w.data.wave=&c->wave[k];
    c->used[k]=2;
    if (!t->emit(t->context,&w)) {
        t->order.problems|=TR_PROBLEM_CAPTURE|TR_PROBLEM_QUEUE;
        c->used[k]=0;
    }
}

void tr_capture_tick(TrMachine *t,uint32_t seq,TrAcc acc) {
    TrCapture *c=&t->capture;
    for (unsigned k=0;k<TR_CAPTURE_SLOTS;++k) {
        if (c->used[k]!=1) continue;
        uint32_t d=seq-c->wave[k].center;
        if (d<=TR_POST) c->wave[k].samples[TR_PRE+d]=acc;
        if (d>=TR_POST) submit(t,k);
    }
    c->history[c->cursor]=acc;
    c->seq[c->cursor]=seq;
    c->cursor=(uint16_t)((c->cursor+1u)%TR_PRE);
    if (c->count<TR_PRE) c->count++;
}

void tr_capture_flush(TrMachine *t) {
    for (unsigned k=0;k<TR_CAPTURE_SLOTS;++k)
        if (t->capture.used[k]==1) submit(t,k);
}
