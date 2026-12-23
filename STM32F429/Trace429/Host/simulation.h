#ifndef TRACE_SIMULATION_H
#define TRACE_SIMULATION_H
#include "journal.h"
#include "nmea.h"

typedef struct {
    Journal journal;
    TrMachine machine;
    TrDetector detector;
    TrFrame frame;
    TrRaw raw;
    TrWrite queue[48];
    uint8_t head,tail;
    uint32_t writes,erases;
    int torn_bytes;
    bool read_failed,hold;
} Simulation;

extern Simulation sim;
extern const TrUid admin_uid,item_a_uid,item_b_uid,other_uid;
extern uint8_t sim_flash[JR_FLASH_END-JR_CFG_BASE];
extern JrIo sim_io;
void sim_reset(void);
void sim_reboot(void);
void sim_bind(void);
void sim_drain(void);
void sim_card(const TrUid *id);
void sim_key(uint8_t action,int delta);
void sim_feed(unsigned frames);
void sim_start(unsigned profile);
void sim_demo(void);
#endif
