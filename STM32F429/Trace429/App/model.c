#include "model.h"
#include <string.h>

void model_catalog(const Journal *j,TrCatalog *out) {
    out->count=0;
    for (unsigned i=0;i<JR_SLOTS;i++) {
        const JrSlot *slot=&j->slots[i];
        if (!slot->order.id||slot->blocked) continue;
        unsigned k=out->count++;
        while (k && out->entries[k-1].order.id<slot->order.id) {
            out->entries[k]=out->entries[k-1];
            --k;
        }
        out->entries[k].order=slot->order;
        out->entries[k].pages=slot->used;
        out->entries[k].points=slot->points;
        out->entries[k].bad=slot->bad;
    }
}

void model_interval(TrInterval *s,uint32_t us,uint32_t skipped) {
    if (!s->intervals || us<s->min_us) s->min_us=us;
    if (us>s->max_us) s->max_us=us;
    s->skipped+=skipped;
    ++s->intervals;
    s->total_us+=us;
    if (s->intervals) s->mean_us=(uint32_t)(s->total_us/s->intervals);
}

void model_status(TrStatus *s,const TrMachine *t,const TrFrame *f,uint32_t now) {
    s->order=t->order;
    s->ms=now;
    s->next_id=t->next_id;
    s->phase=t->state;
    s->countdown=tr_remaining(t,now);
    s->message=tr_message(t,now);
    s->field=t->field;
    s->active=t->active;
    s->role=t->selected_role;
    s->enrolling=t->enrolling;
    s->alert=tr_alarm(t,now);
    s->bound=0;
    for (unsigned i=0;i<TR_ROLES;++i)
        if (tr_valid_uid(&t->bindings.cards[i])) s->bound|=(uint8_t)(1u<<i);
    s->gps=f->raw.fix;
    s->rh=f->raw.rh;
    s->temp=f->raw.temp;
    s->light=f->raw.light;
    s->tilt=f->tilt_deg;
    s->magnitude=f->magnitude;
}

