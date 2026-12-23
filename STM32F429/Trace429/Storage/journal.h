#ifndef TRACE_JOURNAL_H
#define TRACE_JOURNAL_H

#include "trace.h"

/* W25Q256JV. All addresses are absolute. No command changes global addressing. */
#define JR_FLASH_END 0x02000000UL
#define JR_SLOT_BASE 0x01C00000UL
#define JR_CFG_BASE  0x01BFE000UL
#define JR_SLOT_BYTES 0x00100000UL
#define JR_PAGE 256u
#define JR_SECTOR 4096u
#define JR_PAGES (JR_SLOT_BYTES/JR_PAGE)
#define JR_SLOTS 4u
#define JR_MAX_POINTS 512u
#define JR_WAVE_PER_PAGE 36u
#define JR_WAVE_PAGES ((TR_WAVE_LEN+JR_WAVE_PER_PAGE-1u)/JR_WAVE_PER_PAGE)
#define JR_SCHEMA 2u
typedef struct {
    void *ctx;
    bool (*read)(void *ctx,uint32_t addr,void *dst,size_t n);
    bool (*program)(void *ctx,uint32_t addr,const void *page);
    bool (*erase)(void *ctx,uint32_t sector);
} JrIo;
typedef struct {
    TrOrder order;
    uint16_t event[TR_MAX_EVENTS];
    uint16_t wave[TR_MAX_EVENTS];
    uint16_t point[JR_MAX_POINTS];
    uint16_t points, used, bad, last_resume;
    bool blocked;
} JrSlot;
typedef struct {
    JrIo io;
    JrSlot slots[JR_SLOTS];
    TrBindings bindings;
    uint32_t config_sequence, next_id, active;
    unsigned blocked, bad_pages;
    bool ready, config_blocked;
} Journal;

bool jr_mount(Journal *j,JrIo io);
bool jr_write(Journal *j,const TrWrite *w);
const JrSlot *jr_find(const Journal *j,uint32_t id);
bool jr_event(Journal *j,uint32_t order,uint32_t id,TrEvent *out);
bool jr_wave(Journal *j,uint32_t order,uint32_t id,TrWave *out);
bool jr_point(Journal *j,uint32_t order,unsigned index,TrPoint *out);
#endif
