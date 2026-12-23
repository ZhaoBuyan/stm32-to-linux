#ifndef TRACE_MODEL_H
#define TRACE_MODEL_H
#include "trace.h"
#include "journal.h"

enum { DEV_IMU=1, DEV_LIGHT=2, DEV_DHT=4, DEV_GPS=8, DEV_RFID=16,
       DEV_FLASH=32, DEV_SCREEN=64, DEV_WIFI=128 };
enum { LOAD_NET=1, LOAD_STORE=2 };

typedef struct {
    uint32_t intervals, mean_us, min_us, max_us, skipped;
    uint64_t total_us;
} TrInterval;
typedef struct {
    TrInterval load[4]; /* plain, network only, flash only, both */
    uint32_t attempts, imu_errors, raw_lost, frame_lost, uart_errors;
    uint32_t gps_bad, storage_errors, rejected_inputs;
} TrPerf;

typedef struct {
    TrOrder order;
    TrPerf perf;
    TrFix gps;
    uint32_t ms, countdown, next_id, flash_jedec, heap_low;
    uint16_t devices, log_used, log_bad;
    uint8_t phase, message, field, active, role, bound, blocked;
    int16_t temp, rh, light, tilt, magnitude;
    bool alert, enrolling, stock;
} TrStatus;

typedef struct {
    TrOrder order;
    uint16_t points, pages, bad;
} TrHistory;
typedef struct {
    TrHistory entries[JR_SLOTS];
    uint8_t count;
} TrCatalog;

typedef struct {
    void *ctx;
    bool (*live)(void *ctx,TrStatus *out);
    bool (*catalog)(void *ctx,TrCatalog *out);
    bool (*event)(void *ctx,uint32_t order,uint32_t id,TrEvent *out);
    bool (*wave)(void *ctx,uint32_t order,uint32_t id,TrWave *out);
    bool (*point)(void *ctx,uint32_t order,unsigned index,TrPoint *out);
} TrService;
void model_catalog(const Journal *j,TrCatalog *out);
void model_interval(TrInterval *s,uint32_t us,uint32_t skipped);
void model_status(TrStatus *s,const TrMachine *t,const TrFrame *f,uint32_t now);
#endif
