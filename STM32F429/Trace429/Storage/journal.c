#include "journal.h"
#include <string.h>

#define JR_MAGIC 0x32435254u
#define JR_END 0xBA50CAFEu
#define JR_RESERVE 16u
/* Fixed size integer fields, little endian. Versions with changed record layout
 * use another schema. No pointer, enum, bool or floating-point data on flash. */
typedef struct {
    uint32_t event;
    uint16_t first, count;
    TrAcc acc[JR_WAVE_PER_PAGE];
} WaveSlice;
typedef struct {
    uint32_t magic, order, serial;
    uint16_t schema, kind;
    uint8_t payload[232];
    uint32_t crc, end;
} Page;
typedef char CheckPageSize[sizeof(Page)==JR_PAGE?1:-1];
typedef char CheckWaveSize[sizeof(WaveSlice)==224?1:-1];
typedef char CheckOrderSize[sizeof(TrOrder)==128?1:-1];
typedef char CheckEventSize[sizeof(TrEvent)==40?1:-1];

static uint32_t checksum(const void *data,size_t n) {
    const uint8_t *p=(const uint8_t *)data;
    uint32_t v=0xffffffffu;
    for (size_t i=0;i<n;++i) {
        v^=p[i];
        for (int b=0;b<8;++b) v=(v>>1)^((0u-(v&1u))&0xedb88320u);
    }
    return ~v;
}

static bool blank(const Page *p) {
    const uint8_t *b=(const uint8_t *)p;
    for (unsigned i=0;i<sizeof(*p);i++) if (b[i]!=0xff) return false;
    return true;
}

static bool valid(const Page *p) {
    return p->magic==JR_MAGIC && p->end==JR_END && p->schema==JR_SCHEMA &&
           p->crc==checksum(p,offsetof(Page,crc));
}

static void pack(Page *p,uint16_t kind,uint32_t id,uint32_t seq,const void *body,size_t n) {
    memset(p,0xff,sizeof(*p));
    p->magic=JR_MAGIC;
    p->order=id;
    p->serial=seq;
    p->kind=kind;
    p->schema=JR_SCHEMA;
    memcpy(p->payload,body,n);
    p->crc=checksum(p,offsetof(Page,crc));
    p->end=JR_END;
}

static bool put(Journal *j,uint32_t addr,const Page *p) {
    Page readback;
    if (addr<JR_CFG_BASE || addr>JR_FLASH_END-JR_PAGE || addr%JR_PAGE) return false;
    if (!j->io.read(j->io.ctx,addr,&readback,sizeof(readback)) || !blank(&readback)) return false;
    if (!j->io.program(j->io.ctx,addr,p)) return false;
    return j->io.read(j->io.ctx,addr,&readback,sizeof(readback)) && !memcmp(p,&readback,sizeof(*p));
}

static uint32_t address(const Journal *j,const JrSlot *s,unsigned page) {
    return JR_SLOT_BASE+(uint32_t)(s-j->slots)*JR_SLOT_BYTES+page*JR_PAGE;
}

static bool get(Journal *j,const JrSlot *s,unsigned no,Page *p) {
    return no<JR_PAGES && j->io.read(j->io.ctx,address(j,s,no),p,sizeof(*p));
}

static bool correct(const JrSlot *s,const Page *p,unsigned i) {
    return valid(p)&&p->serial==i&&p->order==s->order.id;
}

static bool order_ok(const TrOrder *o,uint32_t id) {
    return id && id==o->id && tr_valid_uid(&o->item) && o->event_count<=TR_MAX_EVENTS && o->profile<2;
}

static bool index_page(JrSlot *s,const Page *p) {
    uint16_t at=(uint16_t)p->serial;
    if (p->kind==TR_WRITE_BEGIN || p->kind==TR_WRITE_CHECKPOINT ||
        p->kind==TR_WRITE_RESUME || p->kind==TR_WRITE_FINISH) {
        TrOrder o;
        memcpy(&o,p->payload,sizeof(o));
        if (!order_ok(&o,p->order) || (p->kind==TR_WRITE_FINISH)!=(o.signed_off!=0)) return false;
        if (p->kind==TR_WRITE_RESUME) s->last_resume=at;
        s->order=o;
    } else if (p->kind==TR_WRITE_EVENT) {
        TrEvent ev;
        memcpy(&ev,p->payload,sizeof(ev));
        if (!ev.id || ev.id>TR_MAX_EVENTS || ev.kind>=TR_KINDS || ev.order!=p->order) return false;
        /* A cut may fall between the event page and its summary checkpoint. */
        if (ev.id>s->order.event_count) {
            s->order.event_count=ev.id;
            s->order.counts[ev.kind]++;
        }
        uint32_t end=ev.at_ms+ev.duration_ms;
        if (end>s->order.elapsed_ms) s->order.elapsed_ms=end;
        s->event[ev.id-1]=at;
    } else if (p->kind==TR_WRITE_WAVE) {
        WaveSlice w;
        memcpy(&w,p->payload,sizeof(w));
        if (!w.event || w.event>TR_MAX_EVENTS || w.first%JR_WAVE_PER_PAGE ||
            w.count>JR_WAVE_PER_PAGE || w.first+w.count>TR_WAVE_LEN || at<=w.first/JR_WAVE_PER_PAGE) return false;
        s->wave[w.event-1]=(uint16_t)(at-w.first/JR_WAVE_PER_PAGE);
    } else if (p->kind==TR_WRITE_POINT) {
        if (s->points>=JR_MAX_POINTS) return false;
        s->point[s->points++]=at;
    } else return false;
    return true;
}

static bool load_slot(Journal *j,JrSlot *s) {
    Page p;
    if (!get(j,s,0,&p)) return false;
    if (blank(&p)) return true;
    if (!valid(&p) || p.kind!=TR_WRITE_BEGIN || p.serial!=0 || !index_page(s,&p)) {
        /* Never erase an unrecognised partition, even if its header looks torn. */
        s->blocked=true; ++j->blocked;
        return true;
    }
    s->used=1;
    for (unsigned i=1;i<JR_PAGES;++i) {
        if (!get(j,s,i,&p)) return false;
        if (blank(&p)) break;
        s->used=(uint16_t)(i+1);
        if (!correct(s,&p,i)||!index_page(s,&p)) {
            ++s->bad;
            ++j->bad_pages;
        }
    }
    if (s->bad) s->order.problems|=TR_PROBLEM_STORE;
    return true;
}

const JrSlot *jr_find(const Journal *j,uint32_t id) {
    if (!id) return NULL;
    for (unsigned i=0;i<JR_SLOTS;i++)
        if (!j->slots[i].blocked && j->slots[i].order.id==id) return &j->slots[i];
    return NULL;
}

static bool load_config(Journal *j) {
    Page p;
    for (unsigned i=0;i<2;i++) {
        if (!j->io.read(j->io.ctx,JR_CFG_BASE+i*JR_SECTOR,&p,sizeof(p))) return false;
        if (blank(&p)) continue;
        if (!valid(&p)||p.kind!=TR_WRITE_BINDINGS||p.order) {
            if (p.magic!=JR_MAGIC||p.schema!=JR_SCHEMA||p.kind!=TR_WRITE_BINDINGS)
                j->config_blocked=true;
            ++j->bad_pages;
            continue;
        }
        if (p.serial>j->config_sequence) {
            j->config_sequence=p.serial;
            memcpy(&j->bindings,p.payload,sizeof(j->bindings));
        }
    }
    return true;
}

bool jr_mount(Journal *j,JrIo io) {
    memset(j,0,sizeof(*j));
    j->io=io;
    if (!io.read||!io.program||!io.erase||!load_config(j)) return false;
    JrSlot *latest=NULL;
    for (unsigned i=0;i<JR_SLOTS;++i) {
        JrSlot *s=&j->slots[i];
        if (!load_slot(j,s)) return false;
        if (!s->blocked && s->order.id && (!latest||latest->order.id<s->order.id)) latest=s;
    }
    j->next_id=latest?latest->order.id+1u:1u;
    if (latest && !latest->order.signed_off) {
        j->active=latest->order.id;
        if (latest->order.interruptions<UINT16_MAX) ++latest->order.interruptions;
        /* Ignore stale active flags even while the operator has not yet
         * scanned the manager card to append the new resume record. */
        latest->last_resume=latest->used;
    }
    j->ready=j->next_id!=0 && !j->config_blocked && j->blocked<JR_SLOTS;
    return j->ready;
}

static bool bind(Journal *j,const TrBindings *b) {
    if (j->config_blocked || j->config_sequence==UINT32_MAX || !tr_valid_uid(b->cards)) return false;
    uint32_t next=j->config_sequence+1u;
    uint32_t addr=JR_CFG_BASE+(next&1u)*JR_SECTOR;
    Page p;
    bool occupied=false;
    /* This configuration sector belongs to us only when the other pages are empty. */
    for (unsigned n=0;n<JR_SECTOR;n+=JR_PAGE) {
        if (!j->io.read(j->io.ctx,addr+n,&p,sizeof(p))) return false;
        if (blank(&p)) continue;
        if (n || p.magic!=JR_MAGIC || p.kind!=TR_WRITE_BINDINGS || p.schema!=JR_SCHEMA) return false;
        occupied=true;
    }
    if (occupied&&!j->io.erase(j->io.ctx,addr)) return false;
    pack(&p,TR_WRITE_BINDINGS,0,next,b,sizeof(*b));
    if (!put(j,addr,&p)) return false;
    j->bindings=*b;
    j->config_sequence=next;
    return true;
}

static bool reclaim(Journal *j,JrSlot *s) {
    Page p;
    if (s->blocked || (s->order.id==j->active && j->active!=0)) return false;
    if (!s->order.id) {
        /* Secretly occupied pages beyond an erased header are foreign data. */
        for (unsigned i=0;i<JR_PAGES;i++) {
            if (!get(j,s,i,&p)) return false;
            if (!blank(&p)) { s->blocked=true;++j->blocked;return false; }
        }
        return true;
    }
    unsigned newer=0;
    for (unsigned i=0;i<JR_SLOTS;i++) {
        const JrSlot *other=&j->slots[i];
        if (!other->blocked && other->order.signed_off && other->order.id>s->order.id) ++newer;
    }
    if (newer<3) return false;
    /* Scan every byte before erasing. Even the oldest slot cannot claim a
     * partition containing another application or another schema. */
    unsigned last=0;
    for (unsigned i=0;i<JR_PAGES;i++) {
        if (!get(j,s,i,&p)) return false;
        if (blank(&p)) continue;
        if (p.magic!=JR_MAGIC || p.order!=s->order.id || p.serial!=i || p.schema!=JR_SCHEMA) return false;
        last=i;
    }
    /* Reverse order preserves the identity page until all tail sectors are gone. */
    for (int n=(int)(last/(JR_SECTOR/JR_PAGE));n>=0;--n)
        if (!j->io.erase(j->io.ctx,address(j,s,0)+(uint32_t)n*JR_SECTOR)) return false;
    memset(s,0,sizeof(*s));
    return true;
}

static bool begin(Journal *j,const TrOrder *o) {
    if (j->active || !order_ok(o,j->next_id) || o->signed_off) return false;
    JrSlot *best=NULL;
    for (unsigned i=0;i<JR_SLOTS;++i) {
        JrSlot *s=&j->slots[i];
        if (s->blocked) continue;
        if (!best || s->order.id<best->order.id) best=s;
    }
    if (!best || !reclaim(j,best)) return false;
    Page p;
    pack(&p,TR_WRITE_BEGIN,o->id,0,o,sizeof(*o));
    if (!put(j,address(j,best,0),&p)) {
        best->blocked=true;
        ++j->blocked;
        return false;
    }
    best->order=*o;
    best->used=1;
    j->active=o->id;
    ++j->next_id;
    return true;
}

static bool append(Journal *j,JrSlot *s,uint8_t type,const void *value,size_t n) {
    if (s->used>=JR_PAGES || n>sizeof(((Page *)0)->payload)) return false;
    if (s->used>=JR_PAGES-JR_RESERVE && type!=TR_WRITE_FINISH && type!=TR_WRITE_RESUME) return false;
    Page p;
    pack(&p,type,s->order.id,s->used,value,n);
    if (!put(j,address(j,s,s->used),&p)) {
        /* Only skip a torn page that is known to contain data. A blank hole
         * would break the scan after reboot, so a failed empty page is retried. */
        if (get(j,s,s->used,&p) && !blank(&p)) {++s->used;++s->bad;++j->bad_pages;}
        return false;
    }
    ++s->used;
    return index_page(s,&p);
}

static bool write_wave(Journal *j,JrSlot *s,const TrWave *wave) {
    if (!wave || wave->order!=s->order.id || !wave->event || wave->event>TR_MAX_EVENTS ||
        s->used+JR_WAVE_PAGES>JR_PAGES-JR_RESERVE) return false;
    for (unsigned i=0;i<TR_WAVE_LEN;i+=JR_WAVE_PER_PAGE) {
        WaveSlice part={0};
        part.event=wave->event;
        part.first=(uint16_t)i;
        part.count=(uint16_t)(TR_WAVE_LEN-i<JR_WAVE_PER_PAGE?TR_WAVE_LEN-i:JR_WAVE_PER_PAGE);
        memcpy(part.acc,wave->samples+i,sizeof(TrAcc)*part.count);
        if (!append(j,s,TR_WRITE_WAVE,&part,sizeof(part))) return false;
    }
    return true;
}

bool jr_write(Journal *j,const TrWrite *w) {
    if (!j->ready || !w) return false;
    if (w->kind==TR_WRITE_BINDINGS) return !j->active && bind(j,&w->data.bindings);
    if (w->kind==TR_WRITE_BEGIN) return w->order==w->data.order.id && begin(j,&w->data.order);
    if (!j->active || w->order!=j->active) return false;
    JrSlot *s=(JrSlot *)jr_find(j,w->order);
    if (!s) return false;
    switch (w->kind) {
    case TR_WRITE_EVENT:
        if (w->data.event.order!=w->order || !w->data.event.id ||
            w->data.event.id>TR_MAX_EVENTS || w->data.event.kind>=TR_KINDS) return false;
        return append(j,s,w->kind,&w->data.event,sizeof(TrEvent));
    case TR_WRITE_WAVE:return write_wave(j,s,w->data.wave);
    case TR_WRITE_POINT:
        return w->data.point.fix.valid && s->points<JR_MAX_POINTS &&
               append(j,s,w->kind,&w->data.point,sizeof(TrPoint));
    case TR_WRITE_CHECKPOINT:case TR_WRITE_RESUME:case TR_WRITE_FINISH:
        if (!order_ok(&w->data.order,w->order) ||
            ((w->kind==TR_WRITE_FINISH)!=(w->data.order.signed_off!=0))) return false;
        if (!append(j,s,w->kind,&w->data.order,sizeof(TrOrder))) return false;
        if (w->kind==TR_WRITE_FINISH) j->active=0;
        return true;
    default:return false;
    }
}

bool jr_event(Journal *j,uint32_t order,uint32_t id,TrEvent *out) {
    const JrSlot *s=jr_find(j,order);
    if (!s || !id || id>TR_MAX_EVENTS || !s->event[id-1]) return false;
    unsigned no=s->event[id-1];
    Page p;
    if (!get(j,s,no,&p) || !correct(s,&p,no) || p.kind!=TR_WRITE_EVENT) return false;
    memcpy(out,p.payload,sizeof(*out));
    if (out->id!=id || out->order!=order || out->kind>=TR_KINDS) return false;
    if ((out->flags&TR_EVT_OPEN) && (s->order.signed_off || no<s->last_resume)) {
        out->flags=(uint8_t)(TR_EVT_GAP|(no<s->last_resume ? TR_EVT_POWER : TR_EVT_SIGN));
        /* The exact end during loss of power is unknowable. Never charge downtime. */
    }
    return true;
}

bool jr_point(Journal *j,uint32_t order,unsigned index,TrPoint *out) {
    const JrSlot *s=jr_find(j,order);
    if (!s || index>=s->points) return false;
    unsigned no=s->point[index];
    Page p;
    if (!get(j,s,no,&p)||!correct(s,&p,no)||p.kind!=TR_WRITE_POINT) return false;
    memcpy(out,p.payload,sizeof(*out));
    return out->fix.valid!=0;
}

bool jr_wave(Journal *j,uint32_t order,uint32_t id,TrWave *w) {
    const JrSlot *s=jr_find(j,order);
    TrEvent event;
    if (!s||!jr_event(j,order,id,&event)||event.kind!=TR_SHOCK) return false;
    w->order=order;w->event=id;w->center=0;
    const TrAcc na={TR_NA,TR_NA,TR_NA};
    for (unsigned i=0;i<TR_WAVE_LEN;++i) w->samples[i]=na;
    if (!s->wave[id-1]) return true;
    for (unsigned i=0;i<JR_WAVE_PAGES;++i) {
        unsigned no=s->wave[id-1]+i;
        Page p;
        if (no>=s->used || !get(j,s,no,&p)||!correct(s,&p,no)||p.kind!=TR_WRITE_WAVE) continue;
        WaveSlice part;
        memcpy(&part,p.payload,sizeof(part));
        if (part.event==id && part.first==i*JR_WAVE_PER_PAGE && part.count<=JR_WAVE_PER_PAGE &&
            part.first+part.count<=TR_WAVE_LEN) memcpy(w->samples+part.first,part.acc,sizeof(TrAcc)*part.count);
    }
    return true;
}

