#include "simulation.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define T sim.machine
#define J sim.journal
#define R sim.raw
#define O sim.machine.order
static void test_roles(void) {
    sim_reset();
    sim_card(&other_uid);
    assert(T.state==TR_EMPTY && tr_message(&T,0)==TR_MSG_UNKNOWN);
    TrCardFilter f={0};
    assert(tr_card_edge(&f,&admin_uid,0));
    assert(!tr_card_edge(&f,&admin_uid,1000));
    assert(!tr_card_edge(&f,NULL,1260));
    assert(!tr_card_edge(&f,&admin_uid,1300));
    assert(!tr_card_edge(&f,NULL,1690));
    assert(tr_card_edge(&f,&admin_uid,1740));
    assert(tr_card_edge(&f,&item_a_uid,1790));
    sim_key(TR_HOLD,0);sim_card(&admin_uid);
    sim_key(TR_HOLD,0);sim_card(&admin_uid);
    assert(tr_message(&T,R.ms)==TR_MSG_DUPLICATE);
    sim_key(TR_HOLD,0);sim_card(&item_a_uid);
    sim_reboot();
    sim_key(TR_HOLD,0);assert(!T.enrolling);
    sim_card(&admin_uid);sim_key(TR_TURN,1);
    sim_key(TR_HOLD,0);sim_card(&item_b_uid);
    sim_card(&item_b_uid);assert(T.state==TR_DRAFT && O.profile==1 && O.id==1);
    sim_key(TR_TURN,1);assert(O.profile==0 && O.limits.shock_mg==1550);
    sim_key(TR_PRESS,0);sim_key(TR_TURN,-2);assert(O.limits.shock_mg==1450);
    sim_card(&item_b_uid);assert(T.state==TR_DRAFT);
    sim_card(&admin_uid);sim_feed(300);assert(tr_remaining(&T,R.ms)==2000);
    R.acc.z=TR_NA;sim_feed(200);assert(T.state==TR_DRAFT);
    assert(tr_message(&T,R.ms)==TR_MSG_KEEP_STILL);
    R.acc.z=1000;
    sim_card(&admin_uid);sim_feed(460);R.acc.x=500;sim_feed(40);
    assert(T.state==TR_DRAFT);
    R.acc.x=0;
    sim_card(&admin_uid);sim_feed(500);
    assert(T.state==TR_MOVING && O.base.z==1000 && O.base_light==200);
    sim_card(&other_uid);assert(T.state==TR_MOVING);
    sim.hold=true;sim_card(&admin_uid);assert(T.state==TR_CLOSING && !O.signed_off && !jr_find(&J,1)->order.signed_off);
    sim.hold=false;sim_drain();assert(T.state==TR_SIGNED);
    sim_reboot();assert(J.next_id==2 && !J.active);
    puts("PASS  UID edges, enrollment, role checks, presets, unstable seal and durable signing");
}

static void test_shock(void) {
    sim_reset(); sim_bind();sim_start(0);
    sim_feed(120);
    R.acc.z=2100;sim_feed(40);R.acc.z=2680;sim_feed(3);
    R.acc.z=1000;sim_feed(35);
    R.acc.x=-2000;sim_feed(2);R.acc.x=0;
    R.ms+=30;R.seq+=3;R.gap_us=40000;
    sim_feed(240);
    assert(O.counts[TR_SHOCK]==2 && O.event_count==2);
    assert(O.missed==3 && O.max_gap_us==40000);
    TrEvent ev;TrWave wave;
    assert(jr_event(&J,1,1,&ev) && ev.peak==2680 && ev.duration_ms==430 && !ev.flags);
    assert(jr_wave(&J,1,1,&wave));
    assert(wave.samples[0].z==1000 && wave.samples[100].z==2100 && wave.samples[142].z==2680);
    assert(wave.samples[178].x==-2000 && wave.samples[180].z==TR_NA);
    assert(wave.samples[182].x==TR_NA && wave.samples[183].x==0 && wave.samples[300].z==1000);
    assert(jr_wave(&J,1,2,&wave) && wave.samples[100].x==-2000 && wave.samples[22].z==2100);
    R.acc.z=2500;sim_feed(4);sim_card(&admin_uid);
    assert(O.signed_off && O.counts[TR_SHOCK]==3);
    assert(jr_wave(&J,1,3,&wave) && wave.samples[103].z==2500 && wave.samples[104].z==TR_NA);
    assert(jr_event(&J,1,3,&ev) && (ev.flags&TR_EVT_SIGN));
    sim_feed(400);assert(O.counts[TR_SHOCK]==3);
    sim_reboot();
    assert(jr_wave(&J,1,1,&wave) && wave.samples[180].z==TR_NA);
    assert(!jr_wave(&J,1,8,&wave) && !jr_event(&J,99,1,&ev));
    puts("PASS  301-slot pre/post history, overlapping peaks, real gaps and early acceptance");
}

static void test_environment(void) {
    sim_reset();sim_bind();sim_start(0);
    R.fix=(TrFix){1750000000,333333333,-124444444,1,0,1,0};
    sim_feed(120);
    TrPoint pos;assert(jr_point(&J,1,0,&pos)&&pos.fix.lat_e7==333333333);
    R.acc=(TrAcc){1000,0,0};sim_feed(90);
    R.acc=(TrAcc){0,0,1000};sim_feed(150);
    assert(!O.counts[TR_TILT]);
    R.fix=(TrFix){0};
    R.acc=(TrAcc){1000,0,0};R.light=2000;
    R.temp=380;R.rh=850;
    sim_feed(500);
    assert(O.counts[TR_TILT]==1 && O.counts[TR_LIGHT]==1 && O.counts[TR_TEMP]==1 && O.counts[TR_RH]==1);
    assert(tr_alarm(&T,R.ms));
    R.acc=(TrAcc){0,0,1000};R.temp=200;R.rh=600;R.light=200;
    sim_feed(246);
    assert(!tr_alarm(&T,R.ms));
    assert(O.max_temp==380 && O.min_temp==200 && O.min_rh==550 && O.max_rh==850);
    assert(O.event_count==4);
    for (unsigned k=1;k<=O.event_count;++k) {
        TrEvent e;
        assert(jr_event(&J,1,k,&e));
        assert(!e.flags && e.duration_ms>4700 && e.duration_ms<5400);
        assert(!e.fix.valid && !e.fix.lat_e7 && !e.fix.lon_e7);
    }
    R.light=1300;sim_feed(80);R.light=TR_NA;
    sim_feed(120);
    TrEvent e;assert(jr_event(&J,1,5,&e)&&e.flags==TR_EVT_GAP);
    R.light=100;
    sim_feed(6400);assert(jr_find(&J,1)->points==1);
    sim_card(&admin_uid);assert(O.signed_off);
    puts("PASS  sustained tilt, temperature, humidity, suspected opening, stale sensors and invalid location");
}

static bool sentence(TrGps *g,const char *body,uint32_t now,bool play) {
    uint8_t sum=0;
    for (const char *p=body;*p;p++) sum^=(uint8_t)*p;
    char buf[130];
    snprintf(buf,sizeof(buf),"$%s*%02X\r\n",body,sum);
    return gps_sentence(g,buf,now,play);
}
static void test_navigation(void) {
    TrGps g={0};
    const char *good="GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W";
    assert(sentence(&g,good,500,false));
    TrFix a=gps_snapshot(&g,1500);
    assert(a.utc==764426120u && a.timed && a.valid && !a.replay);
    assert(a.lat_e7==481173000 && a.lon_e7==115166667);
    assert(sentence(&g,"GNRMC,123520,V,,,,,,,230394,,,N",1600,false));
    a=gps_snapshot(&g,1600);assert(!a.valid && !a.lat_e7 && a.timed);
    assert(sentence(&g,"GNGGA,123521,3430.0000,S,05815.0000,W,1,08,1.1,0,M,0,M,,",1700,false));
    a=gps_snapshot(&g,1700);assert(a.valid&&a.lat_e7==-345000000&&a.lon_e7==-582500000);
    a=gps_snapshot(&g,4201);assert(!a.valid && !a.lat_e7 && !a.lon_e7);
    assert(sentence(&g,good,5000,true) && !sentence(&g,good,5400,false));
    a=gps_snapshot(&g,5400);assert(a.valid && a.replay);
    a=gps_snapshot(&g,20500);assert(!a.valid && !a.replay && !a.timed);
    assert(!gps_sentence(&g,"$GPRMC,010203*01",20600,false));
    assert(!sentence(&g,"GPRMC,120000,A,9000.001,N,01000.0,E,,,290224",21000,false));
    assert(!sentence(&g,"GPRMC,120000,A,0000.001,N,01000.0,E,,,290223",22000,false));
    assert(sentence(&g,good,UINT32_MAX-600u,false));
    a=gps_snapshot(&g,700);assert(a.valid && a.utc==764426120u);
    puts("PASS  NMEA checksums, UTC, RMC/GGA, replay isolation, invalidation, millisecond wrap");
}

static void test_power_loss(void) {
    sim_reset();sim_bind();sim_start(0);
    sim_feed(140);
    R.acc.z=2500;sim_feed(4);
    assert(O.event_count==1);
    sim_reboot();
    assert(T.state==TR_RECOVER && O.interruptions==1 && O.id==1);
    TrEvent interrupted;
    assert(jr_event(&J,1,1,&interrupted) && interrupted.flags==(TR_EVT_POWER|TR_EVT_GAP));
    uint32_t used=O.elapsed_ms;
    sim_feed(1600);assert(O.elapsed_ms==used);
    sim_card(&item_a_uid);assert(T.state==TR_RECOVER);
    sim_card(&admin_uid);assert(T.state==TR_MOVING);
    TrWave w;TrEvent e;
    assert(jr_wave(&J,1,1,&w)&&w.samples[100].z==TR_NA);
    assert(jr_event(&J,1,1,&e) && e.flags&TR_EVT_POWER);
    sim_feed(200);assert(O.elapsed_ms==used+2000);
    sim.torn_bytes=130;
    sim_card(&admin_uid);
    assert(T.state==TR_STORE_FAILED && !O.signed_off);
    sim_reboot();assert(T.state==TR_RECOVER && J.bad_pages==1 && !O.signed_off);
    sim_card(&admin_uid);sim_card(&admin_uid);
    assert(T.state==TR_SIGNED);
    sim_reboot();assert(T.state==TR_EMPTY && jr_find(&J,1)->order.signed_off);
    for (unsigned n=2;n<=7;n++) {
        sim_start(n%2);sim_feed(10);sim_card(&admin_uid);
        assert(T.state==TR_SIGNED && O.id==n);
    }
    sim_reboot();
    for (unsigned n=4;n<=7;n++) assert(jr_find(&J,n) && jr_find(&J,n)->order.signed_off);
    assert(!jr_find(&J,3) && J.next_id==8);
    sim_start(0);
    for (unsigned n=5;n<=7;n++) assert(jr_find(&J,n)->order.signed_off);
    puts("PASS  power interruption, uncommitted finish, resume, four-slot rollover and three retained orders");
}

static void test_torn_pages(void) {
    sim_reset();sim_bind();sim_start(0);
    TrWrite w={0};
    w.order=1;w.kind=TR_WRITE_FINISH;w.data.order=O;w.data.order.signed_off=1;
    unsigned start=JR_SLOT_BASE-JR_CFG_BASE+JR_PAGE;
    for (int cut=0;cut<256;cut++) {
        memset(sim_flash+start,0xff,JR_PAGE);
        assert(jr_mount(&J,sim_io));
        sim.torn_bytes=cut;
        assert(!jr_write(&J,&w));
        assert(jr_mount(&J,sim_io) && J.active==1 && !jr_find(&J,1)->order.signed_off);
    }
    sim_reset();sim_bind();
    TrBindings old=J.bindings;
    TrWrite b={0};
    b.kind=TR_WRITE_BINDINGS;b.data.bindings=old;b.data.bindings.cards[2]=other_uid;
    sim.torn_bytes=111;
    assert(!jr_write(&J,&b));
    sim_reboot();assert(!memcmp(&J.bindings,&old,sizeof(old)));
    puts("PASS  all 256 page cut points and rollback of a torn binding update");
}

static void test_foreign(void) {
    sim_reset();sim_bind();
    const uint32_t first=JR_SLOT_BASE-JR_CFG_BASE;
    memset(sim_flash+first+4096u,0x5a,80);
    sim_card(&item_a_uid);sim_card(&admin_uid);sim_feed(500);
    assert(T.state==TR_DRAFT && J.blocked==1);
    for (unsigned i=0;i<80;i++) assert(sim_flash[first+4096+i]==0x5a);
    sim_card(&admin_uid);sim_feed(500);assert(T.state==TR_MOVING);
    sim_card(&admin_uid);assert(T.state==TR_SIGNED);
    sim.read_failed=true;assert(!jr_mount(&J,sim_io));
    sim_reset();memset(sim_flash,0x6a,sizeof(sim_flash));
    assert(!jr_mount(&J,sim_io));
    assert(!sim.writes && !sim.erases);
    puts("PASS  unknown partition data, read failure and address bounds");
}
int main(void) {
    test_roles();test_shock();test_environment();test_navigation();
    test_power_loss();test_torn_pages();test_foreign();
    sim_demo();
    assert(O.id==3 && O.event_count==5 && O.replay_used);
    puts("PASS  full synthetic three-order scenario");
    return 0;
}
