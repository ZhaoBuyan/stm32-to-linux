#include "trace.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>

static bool before(uint32_t now,uint32_t deadline) {
    return (int32_t)(now-deadline)<0;
}

bool tr_valid_uid(const TrUid *x) {
    return x && (x->n==4 || x->n==7 || x->n==10);
}

bool tr_uid_equal(const TrUid *x,const TrUid *y) {
    return tr_valid_uid(x) && y && x->n==y->n && memcmp(x->b,y->b,x->n)==0;
}

bool tr_card_edge(TrCardFilter *s,const TrUid *id,uint32_t now) {
    /* Pass NULL only after a successful poll reporting an empty field. */
    if (!tr_valid_uid(id)) {
        if (s->has_card && now-s->last_ms>=320u) s->has_card=false;
        return false;
    }
    bool edge=!s->has_card || !tr_uid_equal(&s->held,id);
    s->last_ms=now;
    s->held=*id;
    s->has_card=true;
    return edge;
}

static uint8_t role_for(const TrMachine *t,const TrUid *id) {
    for (unsigned i=0;i<TR_ROLES;++i)
        if (tr_uid_equal(&t->bindings.cards[i],id)) return (uint8_t)i;
    return TR_UNKNOWN;
}

static void note(TrMachine *t,uint8_t m,uint32_t now) {
    t->message=m;
    t->msg_until=now+2600u;
}

uint8_t tr_message(const TrMachine *t,uint32_t now) {
    if (t->enrolling) return TR_MSG_REGISTER;
    return before(now,t->msg_until) ? t->message : TR_MSG_NONE;
}

uint32_t tr_remaining(const TrMachine *t,uint32_t now) {
    uint32_t elapsed=now-t->countdown_ms;
    if (t->state!=TR_COUNTING || elapsed>=TR_COUNTDOWN) return 0;
    return TR_COUNTDOWN-elapsed;
}

bool tr_alarm(const TrMachine *t,uint32_t now) {
    return t->state==TR_MOVING && (t->active || before(now,t->alarm_until));
}

void tr_init(TrMachine *t,const TrBindings *binding,uint32_t next,const TrOrder *pending,
             TrEmit emit,void *context) {
    memset(t,0,sizeof(*t));
    if (binding) t->bindings=*binding;
    t->emit=emit;
    t->context=context;
    t->storage_ready=next!=0;
    t->next_id=next;
    t->selected_role=tr_valid_uid(&t->bindings.cards[0]) ? TR_ITEM_A : TR_ADMIN;
    if (pending && pending->id && !pending->signed_off) {
        t->order=*pending;
        t->state=TR_RECOVER;
    }
}

static bool save(TrMachine *t,const TrWrite *w) {
    if (t->emit && t->emit(t->context,w)) return true;
    t->order.problems|=TR_PROBLEM_QUEUE;
    return false;
}

static bool commit(TrMachine *t,uint8_t kind) {
    TrWrite w={0};
    w.kind=kind;
    w.order=t->order.id;
    if (kind==TR_WRITE_BINDINGS) w.data.bindings=t->proposed;
    else w.data.order=t->order;
    /* Only the writer's copy can claim success while a finish is pending. */
    if (kind==TR_WRITE_FINISH) w.data.order.signed_off=1;
    if (kind!=TR_WRITE_CHECKPOINT) t->pending_kind=kind;
    if (save(t,&w)) return true;
    if (kind!=TR_WRITE_CHECKPOINT) t->pending_kind=0;
    return false;
}

void tr_ack(TrMachine *t,uint8_t type,bool ok,const TrWave *wave,uint32_t now) {
    if (type==TR_WRITE_WAVE) {
        for (unsigned i=0;i<TR_CAPTURE_SLOTS;++i)
            if (wave==&t->capture.wave[i]) t->capture.used[i]=0;
    }
    if (!ok) {
        t->order.problems|=TR_PROBLEM_STORE;
        note(t,TR_MSG_STORE,now);
    }
    if (!type || type!=t->pending_kind) return;
    t->pending_kind=0;
    if (!ok) {
        if (type==TR_WRITE_BEGIN) t->state=TR_DRAFT;
        else if (type==TR_WRITE_RESUME) t->state=TR_RECOVER;
        else if (type==TR_WRITE_FINISH) t->state=TR_STORE_FAILED;
        return;
    }
    if (type==TR_WRITE_BINDINGS) {
        t->bindings=t->proposed;
        if (t->selected_role==TR_ADMIN) {
            t->authorized=true;
            t->auth_until=now+30000u;
            t->selected_role=TR_ITEM_A;
        } else {
            t->selected_role=TR_ITEM_B;
        }
        note(t,TR_MSG_BOUND,now);
    } else if (type==TR_WRITE_BEGIN || type==TR_WRITE_RESUME) {
        t->state=TR_MOVING;
        t->elapsed_before=t->order.elapsed_ms;
        t->run_start_ms=now;
        t->last_save=now;
        t->last_fix=now-TR_POSITION_PERIOD;
        t->active=0;
        t->alarm_until=now;
        t->have_seq=false;
        if (!++t->run) ++t->run;
        memset(t->open,0,sizeof(t->open));
        t->capture.count=t->capture.cursor=0;
        if (type==TR_WRITE_BEGIN) ++t->next_id;
        note(t,TR_MSG_NONE,now);
    } else if (type==TR_WRITE_FINISH) {
        t->order.signed_off=1;
        t->state=TR_SIGNED;
        note(t,TR_MSG_SAVED,now);
    }
}

static int clamp(int n,int lo,int hi) {
    return n<lo ? lo : n>hi ? hi : n;
}

static void edit(TrMachine *t,int step) {
    TrLimits *v=&t->order.limits;
    switch (t->field) {
    case 0: t->order.profile^=1u; *v=tr_profile(t->order.profile); break;
    case 1: v->shock_mg=(uint16_t)clamp(v->shock_mg+step*50,1250,7500); break;
    case 2: v->tilt_deg=(uint16_t)clamp(v->tilt_deg+step*5,10,90); break;
    case 3: v->tilt_seconds=(uint16_t)clamp(v->tilt_seconds+step,1,60); break;
    case 4: v->temp_lo=(int16_t)clamp(v->temp_lo+step*10,-100,v->temp_hi-20); break;
    case 5: v->temp_hi=(int16_t)clamp(v->temp_hi+step*10,v->temp_lo+20,600); break;
    case 6: v->rh_lo=(int16_t)clamp(v->rh_lo+step*10,0,v->rh_hi-30); break;
    case 7: v->rh_hi=(int16_t)clamp(v->rh_hi+step*10,v->rh_lo+30,1000); break;
    case 8: v->light_delta=(uint16_t)clamp(v->light_delta+step*50,100,4000); break;
    default: break;
    }
}

void tr_input(TrMachine *t,uint8_t key,int delta,uint32_t ms) {
    if (t->pending_kind) return;
    if (t->state==TR_DRAFT) {
        if (key==TR_PRESS) t->field=(uint8_t)((t->field+1u)%TR_FIELDS);
        if (key==TR_TURN && delta) edit(t,clamp(delta,-20,20));
        if (key==TR_HOLD) {
            memset(&t->order,0,sizeof(t->order));
            t->state=TR_EMPTY;
        }
        return;
    }
    if (t->state==TR_COUNTING && key==TR_HOLD) {
        t->state=TR_DRAFT;
        return;
    }
    if (t->state!=TR_EMPTY && t->state!=TR_SIGNED) return;
    if (t->enrolling) {
        if (key!=TR_TURN) t->enrolling=false;
        return;
    }
    if (key==TR_TURN && delta) {
        t->selected_role=(uint8_t)((t->selected_role+(delta>0?1:2))%TR_ROLES);
        note(t,TR_MSG_ROLE,ms);
    }
    if (key==TR_HOLD) {
        if (!t->storage_ready) { note(t,TR_MSG_STORE,ms); return; }
        if (!tr_valid_uid(&t->bindings.cards[TR_ADMIN])) t->selected_role=TR_ADMIN;
        else if (!t->authorized || !before(ms,t->auth_until)) {
            note(t,TR_MSG_NEED_ADMIN,ms); return;
        }
        t->enrolling=true;
        t->enroll_until=ms+15000u;
    }
}

static void write_event(TrMachine *t,unsigned k) {
    TrWrite w={0};
    w.order=t->order.id;
    w.kind=TR_WRITE_EVENT;
    w.data.event=t->open[k];
    if (!save(t,&w)) t->order.problems|=TR_PROBLEM_STORE;
}

static void finish(TrMachine *t,uint32_t now) {
    t->state=TR_CLOSING;
    t->active=0;
    t->order.elapsed_ms=t->elapsed_before+(now-t->run_start_ms);
    if (now-t->last_frame_ms>TR_GPS_TTL) memset(&t->order.arrival,0,sizeof(TrFix));
    for (unsigned k=0;k<TR_KINDS;++k) {
        TrEvent *ev=&t->open[k];
        if (ev->flags&TR_EVT_OPEN) {
            ev->flags=TR_EVT_SIGN;
            ev->duration_ms=t->order.elapsed_ms-ev->at_ms;
            write_event(t,k);
        }
    }
    tr_capture_flush(t);
    if (!commit(t,TR_WRITE_FINISH)) t->state=TR_STORE_FAILED;
}

void tr_card(TrMachine *t,const TrUid *id,uint32_t ms) {
    if (!tr_valid_uid(id)) return;
    if (t->pending_kind) {note(t,TR_MSG_BUSY,ms);return;}
    uint8_t role=role_for(t,id);
    if (t->enrolling && before(ms,t->enroll_until)) {
        if (role!=TR_UNKNOWN && t->selected_role!=role) {
            note(t,TR_MSG_DUPLICATE,ms);
            t->enrolling=false;
            return;
        }
        t->proposed=t->bindings;
        t->proposed.cards[t->selected_role]=*id;
        t->enrolling=false;
        if (!commit(t,TR_WRITE_BINDINGS)) note(t,TR_MSG_STORE,ms);
        return;
    }
    t->enrolling=false;
    if (role==TR_UNKNOWN) { note(t,TR_MSG_UNKNOWN,ms); return; }
    if (t->state==TR_EMPTY || t->state==TR_SIGNED) {
        if (role==TR_ADMIN) {
            t->authorized=true;
            t->auth_until=ms+30000u;
            note(t,TR_MSG_NEED_ITEM,ms);
            return;
        }
        if (!t->storage_ready || !t->next_id) { note(t,TR_MSG_STORE,ms); return; }
        if (!tr_valid_uid(&t->bindings.cards[TR_ADMIN])) {note(t,TR_MSG_NEED_PAIR,ms);return;}
        t->authorized=false;
        memset(&t->order,0,sizeof(t->order));
        t->order.item=*id;
        t->order.id=t->next_id;
        t->order.profile=(uint8_t)(role-1u);
        t->order.limits=tr_profile(t->order.profile);
        t->field=0;
        t->state=TR_DRAFT;
        note(t,TR_MSG_NONE,ms);
    } else if (role!=TR_ADMIN) {
        note(t,TR_MSG_NEED_ADMIN,ms);
    } else if (t->state==TR_DRAFT) {
        t->state=TR_COUNTING;
        t->countdown_ms=ms;
        t->base_n=0;
        t->base_moved=false;
        t->sum_x=t->sum_y=t->sum_z=t->sum_light=0;
        note(t,TR_MSG_NONE,ms);
    } else if (t->state==TR_MOVING) {
        finish(t,ms);
    } else if (t->state==TR_RECOVER) {
        t->state=TR_RESUMING;
        if (!commit(t,TR_WRITE_RESUME)) t->state=TR_RECOVER;
    } else if (t->state==TR_STORE_FAILED) {
        t->state=TR_CLOSING;
        if (!commit(t,TR_WRITE_FINISH)) t->state=TR_STORE_FAILED;
    }
}

static void seal(TrMachine *t,const TrFrame *f) {
    const TrRaw *r=&f->raw;
    uint32_t age=r->ms-t->countdown_ms;
    if (age<TR_COUNTDOWN-1000u || (int32_t)age<0) return;
    TrAcc a=r->acc;
    if (tr_valid_acc(a) && r->light!=TR_NA) {
        if (!t->base_n) t->first_base=a;
        if (abs(t->first_base.x-a.x)>160 || abs(t->first_base.y-a.y)>160 ||
            abs(t->first_base.z-a.z)>160) t->base_moved=true;
        t->sum_x+=a.x;
        t->sum_y+=a.y;
        t->sum_z+=a.z;
        t->sum_light+=r->light;
        ++t->base_n;
    }
    if (age<TR_COUNTDOWN) return;
    int n=(int)t->base_n;
    if (n>0) {
        t->order.base.x=(int16_t)(t->sum_x/n);
        t->order.base.y=(int16_t)(t->sum_y/n);
        t->order.base.z=(int16_t)(t->sum_z/n);
        t->order.base_light=(uint16_t)(t->sum_light/n);
    }
    TrAcc b=t->order.base;
    int norm2=b.x*b.x+b.y*b.y+b.z*b.z;
    if (t->base_moved || t->base_n<TR_MIN_BASE || norm2<800*800 || norm2>1200*1200) {
        t->state=TR_DRAFT;
        note(t,TR_MSG_KEEP_STILL,r->ms);
        return;
    }
    t->order.departure=r->fix;
    t->order.replay_used=r->fix.replay;
    t->state=TR_STARTING;
    if (!commit(t,TR_WRITE_BEGIN)) {
        t->state=TR_DRAFT;
        note(t,TR_MSG_STORE,r->ms);
    }
}

static int16_t threshold(const TrLimits *p,unsigned k,int16_t v) {
    switch (k) {
    case TR_SHOCK:return (int16_t)p->shock_mg;
    case TR_TILT:return (int16_t)p->tilt_deg;
    case TR_TEMP:return v<p->temp_lo?p->temp_lo:p->temp_hi;
    case TR_RH:return v<p->rh_lo?p->rh_lo:p->rh_hi;
    default:return (int16_t)p->light_delta;
    }
}

static void observe(TrMachine *t,const TrFrame *f) {
    TrOrder *o=&t->order;
    const TrRaw *r=&f->raw;
    o->elapsed_ms=t->elapsed_before+(r->ms-t->run_start_ms);
    o->arrival=r->fix;
    o->replay_used|=r->fix.replay;
    if (t->have_seq) {
        uint32_t steps=r->seq-t->last_seq;
        if (steps>1 && steps<0x80000000u) o->missed+=steps-1u;
        if (o->max_gap_us<r->gap_us) o->max_gap_us=r->gap_us;
    }
    t->last_seq=r->seq;
    t->have_seq=true;
    if (tr_valid_acc(r->acc)) ++o->samples;
    else { ++o->missed; o->problems|=TR_PROBLEM_SENSOR; }
    if (r->temp!=TR_NA && r->rh!=TR_NA) {
        if (!o->has_environment || r->temp<o->min_temp) o->min_temp=r->temp;
        if (!o->has_environment || r->temp>o->max_temp) o->max_temp=r->temp;
        if (!o->has_environment || r->rh<o->min_rh) o->min_rh=r->rh;
        if (!o->has_environment || r->rh>o->max_rh) o->max_rh=r->rh;
        o->has_environment=1;
    } else if (o->elapsed_ms>TR_SENSOR_TTL) o->problems|=TR_PROBLEM_SENSOR;
    if (r->light==TR_NA) o->problems|=TR_PROBLEM_SENSOR;
    t->active=f->active;
    if (f->started) t->alarm_until=r->ms+1500u;
    for (unsigned k=0;k<TR_KINDS;++k) {
        uint8_t mask=(uint8_t)(1u<<k);
        TrEvent *e=&t->open[k];
        if (f->started&mask) {
            o->counts[k]++;
            if (o->event_count>=TR_MAX_EVENTS) {
                o->problems|=TR_PROBLEM_LIMIT;
                note(t,TR_MSG_LIMIT,r->ms);
                continue;
            }
            memset(e,0,sizeof(*e));
            e->id=++o->event_count;
            e->order=o->id;
            e->kind=(uint8_t)k;
            e->at_ms=o->elapsed_ms-(r->ms-f->since[k]);
            e->fix=f->at[k];
            e->peak=f->peaks[k];
            e->threshold=threshold(&o->limits,k,e->peak);
            e->flags=TR_EVT_OPEN;
            write_event(t,k);
            if (k==TR_SHOCK) tr_capture_start(t,e->id,r->seq);
        }
        if (!(e->flags&TR_EVT_OPEN)) continue;
        e->peak=f->peaks[k];
        if (f->ended&mask) {
            e->duration_ms=f->until[k]-f->since[k];
            e->flags=(f->lost&mask)?TR_EVT_GAP:0;
            write_event(t,k);
        }
    }
    tr_capture_tick(t,r->seq,r->acc);
    if (r->fix.valid && r->ms-t->last_fix>=TR_POSITION_PERIOD) {
        TrWrite w={0};
        w.kind=TR_WRITE_POINT;
        w.order=o->id;
        w.data.point.elapsed_ms=o->elapsed_ms;
        w.data.point.fix=r->fix;
        if (save(t,&w)) t->last_fix=r->ms;
        else t->last_fix=r->ms-TR_POSITION_PERIOD+1000u;
    }
    if (r->ms-t->last_save>=TR_PAGE_PERIOD || f->started || f->ended) {
        commit(t,TR_WRITE_CHECKPOINT);
        t->last_save=r->ms;
    }
}

void tr_frame(TrMachine *t,const TrFrame *f) {
    uint32_t now=f->raw.ms;
    t->last_frame_ms=now;
    if (t->enrolling && !before(now,t->enroll_until)) t->enrolling=false;
    if (t->authorized && !before(now,t->auth_until)) t->authorized=false;
    if (!before(now,t->msg_until)) t->message=TR_MSG_NONE;
    if (t->state==TR_COUNTING) seal(t,f);
    else if (t->state==TR_MOVING && f->run==t->run && (int32_t)(now-t->run_start_ms)>=0)
        observe(t,f);
}

