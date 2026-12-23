#include "inputs.h"
/* The caller supplies sampled Gray code (A as MSB) and a logical pressed bit. */
bool input_poll(Encoder *s,uint8_t ab,bool down,uint32_t now,Input *out) {
    static const int8_t dir[16]={0,1,-1,0,-1,0,0,1,1,0,0,-1,0,-1,1,0};
    ab&=3u;
    if (!s->initialized) {
        s->initialized=true;
        s->ab=ab;
        s->raw=(uint8_t)down;
        s->changed_ms=now;
    }
    if ((ab^s->ab)==3) s->quarters=0;
    s->quarters+=dir[(s->ab<<2)|ab];
    s->ab=ab;
    out->step=0;
    if (down!=s->raw) {
        s->raw=(uint8_t)down;
        s->changed_ms=now;
    }
    if (s->raw!=s->stable && now-s->changed_ms>=25u) {
        s->stable=s->raw;
        if (down) {s->pressed_ms=now; s->held=false;}
        else if (!s->held) {out->key=TR_PRESS;return true;}
    }
    if (s->stable && !s->held && now-s->pressed_ms>=1600u) {
        s->held=true;
        out->key=TR_HOLD;
        return true;
    }
    if (s->quarters>=4 || s->quarters<=-4) {
        out->key=TR_TURN;
        out->step=s->quarters>0?1:-1;
        s->quarters=0;
        return true;
    }
    return false;
}

bool dht_decode(const uint16_t edges[42],int16_t *temp,int16_t *rh) {
    /* Consecutive falling edges measure low plus high. The preamble is about
     * 160 us, a zero about 76 us, and a one about 120 us. */
    uint16_t pre=(uint16_t)(edges[1]-edges[0]);
    if (pre<130 || pre>195) return false;
    uint8_t b[5]={0};
    for (unsigned i=0;i<40;++i) {
        uint16_t dt=(uint16_t)(edges[i+2]-edges[i+1]);
        if (dt<54 || dt>145) return false;
        b[i/8]=(uint8_t)((b[i/8]<<1)|(dt>=98));
    }
    if ((uint8_t)(b[0]+b[1]+b[2]+b[3])!=b[4] || b[1]>9 || (b[3]&127)>9) return false;
    int h=b[0]*10+b[1],t=b[2]*10+(b[3]&127);
    if (b[3]&128) t=-t;
    if (h>1000 || t< -200 || t>650) return false;
    *temp=(int16_t)t;*rh=(int16_t)h;
    return true;
}
