#include "trace.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>

bool tr_valid_acc(TrAcc a) {
    return a.x!=TR_NA && a.y!=TR_NA && a.z!=TR_NA;
}

TrLimits tr_profile(unsigned profile) {
    const TrLimits instrument={1550,30,2,650,50,320,200,750};
    const TrLimits general={2200,45,4,1000,0,400,100,850};
    return profile ? general : instrument;
}

TrControl tr_control(const TrMachine *t) {
    TrControl c;
    memset(&c,0,sizeof(c));
    if (t->state==TR_MOVING) {
        c.run=t->run;
        c.limits=t->order.limits;
        c.base=t->order.base;
        c.base_light=t->order.base_light;
    }
    return c;
}

static void latch(TrLatch *l,TrFrame *f,unsigned k,int16_t value,bool danger,bool safe,
                  uint32_t hold,uint32_t clear,int middle) {
    const uint8_t mask=(uint8_t)(1u<<k);
    const uint32_t now=f->raw.ms;
    if (value==TR_NA) {
        l->pending=0;
        l->clearing=0;
        if (l->active && now-l->last>=1000u) {
            l->active=0;
            f->ended|=mask;
            f->lost|=mask;
        }
    } else if (!l->active) {
        if (!danger) l->pending=0;
        else {
            if (!l->pending) {
                l->pending=1;
                l->since=now;
                l->at=f->raw.fix;
                l->peak=value;
            }
            if (abs(value-middle)>abs(l->peak-middle)) l->peak=value;
            l->last=now;
            if (now-l->since>=hold) {
                l->pending=0;
                l->active=1;
                f->started|=mask;
            }
        }
    } else if (safe) {
        if (!l->clearing) {
            l->relaxed=now;
            l->clearing=1;
        }
        if (now-l->relaxed>=clear) {
            f->ended|=mask;
            l->active=0;
            l->clearing=0;
            l->last=l->relaxed;
        }
    } else {
        l->clearing=0;
        l->last=now;
        if (abs(value-middle)>abs(l->peak-middle)) l->peak=value;
    }
    if (l->active) f->active|=mask;
    f->peaks[k]=l->peak;
    f->since[k]=l->since;
    f->until[k]=l->last;
    f->at[k]=l->at;
}

static int16_t angle(TrDetector *d,const TrControl *c,TrAcc a,int mag) {
    /* A short impact should not rotate the gravity estimate. */
    if (mag<700 || mag>1300) return TR_NA;
    if (!d->have_vector) {
        d->gx=a.x; d->gy=a.y; d->gz=a.z;
        d->have_vector=true;
    } else {
        d->gx+=0.09f*(a.x-d->gx);
        d->gy+=0.09f*(a.y-d->gy);
        d->gz+=0.09f*(a.z-d->gz);
    }
    const float x=c->base.x,y=c->base.y,z=c->base.z;
    float len=sqrtf((x*x+y*y+z*z)*(d->gx*d->gx+d->gy*d->gy+d->gz*d->gz));
    if (len<1.0f) return TR_NA;
    float cos_a=(x*d->gx+y*d->gy+z*d->gz)/len;
    if (cos_a>1.0f) cos_a=1.0f;
    if (cos_a< -1.0f) cos_a=-1.0f;
    return (int16_t)(acosf(cos_a)*57.29577951f+0.5f);
}

void tr_detect(TrDetector *d,const TrControl *c,const TrRaw *r,TrFrame *f) {
    memset(f,0,sizeof(*f));
    f->raw=*r;
    f->run=c->run;
    if (d->run!=c->run) {
        memset(d,0,sizeof(*d));
        d->run=c->run;
    }
    if (r->seq-d->seq>1u) {
        /* No proof of sustained tilt before the break. Never manufacture samples. */
        for (unsigned i=0;i<TR_KINDS;++i) {
            d->latch[i].pending=0;
            d->latch[i].clearing=0;
        }
        d->have_vector=false;
    }
    d->seq=r->seq;
    f->tilt_deg=TR_NA;
    f->magnitude=TR_NA;
    if (tr_valid_acc(r->acc)) {
        float x=r->acc.x,y=r->acc.y,z=r->acc.z;
        float mag=sqrtf(x*x+y*y+z*z);
        if (mag>32767.0f) mag=32767.0f;
        f->magnitude=(int16_t)(mag+0.5f);
        if (c->run) f->tilt_deg=angle(d,c,r->acc,f->magnitude);
    }
    if (!c->run) return;
    const TrLimits *p=&c->limits;
    int16_t g=f->magnitude,tilt=f->tilt_deg,t=r->temp,h=r->rh;
    int16_t light=r->light==TR_NA ? TR_NA : (int16_t)abs((int)r->light-c->base_light);
    latch(d->latch+TR_SHOCK,f,TR_SHOCK,g,g>=p->shock_mg,g<p->shock_mg-150,0,300,0);
    latch(d->latch+TR_TILT,f,TR_TILT,tilt,tilt>=p->tilt_deg,tilt<p->tilt_deg-3,
          1000u*p->tilt_seconds,500,0);
    latch(d->latch+TR_TEMP,f,TR_TEMP,t,t<p->temp_lo||t>p->temp_hi,
          t>=p->temp_lo+5&&t<=p->temp_hi-5,1000,1000,(p->temp_lo+p->temp_hi)/2);
    latch(d->latch+TR_RH,f,TR_RH,h,h<p->rh_lo||h>p->rh_hi,
          h>=p->rh_lo+10&&h<=p->rh_hi-10,1000,1000,(p->rh_lo+p->rh_hi)/2);
    latch(d->latch+TR_LIGHT,f,TR_LIGHT,light,light>=p->light_delta,
          light<p->light_delta*3/4,300,500,0);
}
