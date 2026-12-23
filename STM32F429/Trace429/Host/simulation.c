#include "simulation.h"
#include <assert.h>
#include <string.h>

Simulation sim;
const TrUid admin_uid={4,{1,2,3,4}},item_a_uid={4,{1,3,5,7}},
            item_b_uid={7,{7,2,1,4,5,9,2}},other_uid={4,{9,9,9,9}};
uint8_t sim_flash[JR_FLASH_END-JR_CFG_BASE];

static bool read_mem(void *ctx,uint32_t a,void *data,size_t n) {
    (void)ctx;
    assert(n<=JR_PAGE && a>=JR_CFG_BASE && a<=JR_FLASH_END-n);
    if (sim.read_failed) return false;
    memcpy(data,&sim_flash[a-JR_CFG_BASE],n);
    return true;
}
static bool program(void *ctx,uint32_t a,const void *p) {
    (void)ctx;
    assert(!(a%JR_PAGE) && a>=JR_CFG_BASE && a<=JR_FLASH_END-JR_PAGE);
    unsigned n=sim.torn_bytes<0 ? JR_PAGE : (unsigned)sim.torn_bytes;
    uint8_t *to=&sim_flash[a-JR_CFG_BASE];
    for (unsigned i=0;i<JR_PAGE;i++) assert(to[i]==0xff);
    memcpy(to,p,n);
    ++sim.writes;
    sim.torn_bytes=-1;
    return n==JR_PAGE;
}
static bool erase(void *ctx,uint32_t a) {
    (void)ctx;
    assert(!(a%JR_SECTOR) && a>=JR_CFG_BASE && a<=JR_FLASH_END-JR_SECTOR);
    memset(&sim_flash[a-JR_CFG_BASE],0xff,JR_SECTOR);
    ++sim.erases;
    return true;
}
JrIo sim_io={NULL,read_mem,program,erase};

static bool enqueue(void *ctx,const TrWrite *w) {
    (void)ctx;
    unsigned next=(sim.head+1u)%48u;
    if (next==sim.tail) return false;
    sim.queue[sim.head]=*w;
    sim.head=(uint8_t)next;
    return true;
}
void sim_drain(void) {
    while (sim.tail!=sim.head && !sim.hold) {
        TrWrite w=sim.queue[sim.tail];
        sim.tail=(uint8_t)((sim.tail+1u)%48u);
        bool ok=jr_write(&sim.journal,&w);
        tr_ack(&sim.machine,w.kind,ok,w.kind==TR_WRITE_WAVE?w.data.wave:NULL,sim.raw.ms);
    }
}
void sim_reboot(void) {
    memset(&sim,0,sizeof(sim));
    sim.torn_bytes=-1;
    sim.raw.acc.z=1000;
    sim.raw.gap_us=10000;
    sim.raw.temp=210;
    sim.raw.rh=550;
    sim.raw.light=200;
    assert(jr_mount(&sim.journal,sim_io));
    const JrSlot *slot=jr_find(&sim.journal,sim.journal.active);
    tr_init(&sim.machine,&sim.journal.bindings,sim.journal.next_id,slot?&slot->order:NULL,enqueue,NULL);
}
void sim_reset(void) {
    memset(sim_flash,0xff,sizeof(sim_flash));
    sim_reboot();
}
void sim_card(const TrUid *id) {
    tr_card(&sim.machine,id,sim.raw.ms);
    sim_drain();
}
void sim_key(uint8_t action,int delta) {
    tr_input(&sim.machine,action,delta,sim.raw.ms);
}
void sim_feed(unsigned n) {
    for (unsigned i=0;i<n;i++) {
        ++sim.raw.seq;
        sim.raw.ms+=TR_SAMPLE_MS;
        TrControl c=tr_control(&sim.machine);
        tr_detect(&sim.detector,&c,&sim.raw,&sim.frame);
        tr_frame(&sim.machine,&sim.frame);
        sim_drain();
        sim.raw.gap_us=10000;
    }
}
void sim_bind(void) {
    sim_key(TR_HOLD,0); sim_card(&admin_uid);
    sim_key(TR_HOLD,0); sim_card(&item_a_uid);
    sim_key(TR_HOLD,0); sim_card(&item_b_uid);
    assert(tr_uid_equal(sim.machine.bindings.cards+TR_ITEM_B,&item_b_uid));
}
void sim_start(unsigned profile) {
    sim_card(profile?&item_b_uid:&item_a_uid);
    assert(sim.machine.state==TR_DRAFT);
    sim_card(&admin_uid);
    sim_feed(500);
    assert(sim.machine.state==TR_MOVING);
}

/* Synthetic demonstration. Never linked into either device. The replay
 * clock follows the same timeline as the samples, including lost ticks. */
static void demo_tick(unsigned n,unsigned trip,uint32_t start) {
    while (n--) {
        uint32_t dt=sim.raw.ms-start+TR_SAMPLE_MS;
        sim.raw.fix.utc=1767225600u+3600u*trip+dt/1000u;
        sim.raw.fix.lat_e7=312304000+(int32_t)(dt/1000u)*41;
        sim.raw.fix.lon_e7=1214737000+(int32_t)(dt/1000u)*76;
        if (trip==1 && dt>=1200 && dt<6500) {
            sim.raw.fix.valid=0;
            sim.raw.fix.lat_e7=sim.raw.fix.lon_e7=0;
        } else sim.raw.fix.valid=1;
        sim_feed(1);
    }
}
void sim_demo(void) {
    static const int16_t pulse[][3]={
        {480,-340,2670},{-515,290,1210},{-370,412,545},{195,-120,270},
        {388,-255,830},{95,-111,1240},{-224,158,1360},{-203,206,1110},
        {74,22,830},{155,-161,699},{30,-112,890},{-65,63,1140},
        {-115,102,1225},{-16,50,1042},{94,-70,920},{68,-42,910},
        {17,10,1070},{-52,19,1050},{-13,25,985},{22,-10,945}
    };
    sim_reset();
    sim_bind();
    for (unsigned i=0;i<3;i++) {
        sim.raw.acc=(TrAcc){0,0,1000};
        sim.raw.fix=(TrFix){1767225600u+3600u*i,312304000,1214737000,1,1,1,0};
        sim_start(i%2);
        uint32_t start=sim.raw.ms;
        demo_tick(150,i,start);
        for (size_t j=0;j<sizeof(pulse)/sizeof(pulse[0]);j++) {
            sim.raw.acc=(TrAcc){pulse[j][0],pulse[j][1],pulse[j][2]};
            demo_tick(1,i,start);
        }
        sim.raw.acc=(TrAcc){0,0,1000};
        demo_tick(8,i,start);
        if (i==2) {
            sim.raw.seq+=3;sim.raw.ms+=30;sim.raw.gap_us=40000;
        } else demo_tick(3,i,start);
        demo_tick(215,i,start);
        sim.raw.light=2550;
        sim.raw.temp=430;
        sim.raw.rh=900;
        sim.raw.acc=(TrAcc){1000,0,0};
        demo_tick(520,i,start);
        sim.raw.acc=(TrAcc){0,0,1000};
        sim.raw.temp=215;sim.raw.rh=550;sim.raw.light=200;
        demo_tick(205,i,start);
        sim_card(&admin_uid);
        assert(sim.machine.state==TR_SIGNED);
    }
}
