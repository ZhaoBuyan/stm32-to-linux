#ifndef TRACE429_H
#define TRACE429_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

/* Units crossing task and storage boundaries are explicit. Times are monotonic
 * milliseconds within a run, UTC seconds only when a trusted sentence exists. */
#define TR_HZ 100u
#define TR_SAMPLE_MS 10u
#define TR_PRE 100u
#define TR_POST 200u
#define TR_WAVE_LEN (TR_PRE + 1u + TR_POST)
#define TR_CAPTURE_SLOTS 8u
#define TR_NA INT16_MIN
#define TR_MAX_EVENTS 256u
#define TR_KINDS 5u
#define TR_ROLES 3u
#define TR_FIELDS 9u
#define TR_COUNTDOWN 5000u
#define TR_PAGE_PERIOD 30000u
#define TR_POSITION_PERIOD 60000u
#define TR_MIN_BASE 80u
#define TR_SENSOR_TTL 6000u
#define TR_GPS_TTL 2500u

enum { TR_SHOCK, TR_TILT, TR_TEMP, TR_RH, TR_LIGHT };
enum { TR_EMPTY, TR_DRAFT, TR_COUNTING, TR_STARTING, TR_MOVING, TR_CLOSING,
       TR_SIGNED, TR_RECOVER, TR_RESUMING, TR_STORE_FAILED };
enum { TR_ADMIN, TR_ITEM_A, TR_ITEM_B, TR_UNKNOWN=255 };
enum { TR_EVT_OPEN=1, TR_EVT_GAP=2, TR_EVT_SIGN=4, TR_EVT_POWER=8 };
enum { TR_PROBLEM_STORE=1, TR_PROBLEM_CAPTURE=2, TR_PROBLEM_LIMIT=4,
       TR_PROBLEM_SENSOR=8, TR_PROBLEM_QUEUE=16 };
enum { TR_MSG_NONE, TR_MSG_UNKNOWN, TR_MSG_NEED_ITEM, TR_MSG_NEED_ADMIN,
       TR_MSG_KEEP_STILL, TR_MSG_STORE, TR_MSG_REGISTER, TR_MSG_DUPLICATE,
       TR_MSG_SAVED, TR_MSG_NEED_PAIR, TR_MSG_BOUND, TR_MSG_BUSY, TR_MSG_ROLE,
       TR_MSG_UNAVAILABLE, TR_MSG_CONTINUE, TR_MSG_CARD_REMOVED, TR_MSG_LIMIT };
enum { TR_TURN, TR_PRESS, TR_HOLD };
enum { TR_WRITE_BINDINGS=1, TR_WRITE_BEGIN, TR_WRITE_CHECKPOINT, TR_WRITE_EVENT,
       TR_WRITE_WAVE, TR_WRITE_POINT, TR_WRITE_FINISH, TR_WRITE_RESUME };
typedef struct { uint8_t n, b[10]; } TrUid;
typedef struct { TrUid cards[TR_ROLES]; } TrBindings;
typedef struct { int16_t x,y,z; } TrAcc;
typedef struct {
    uint32_t utc;
    int32_t lat_e7, lon_e7;
    uint8_t valid, replay, timed, reserved;
} TrFix;
typedef struct { uint32_t elapsed_ms; TrFix fix; } TrPoint;
typedef struct {
    uint16_t shock_mg, tilt_deg, tilt_seconds, light_delta;
    int16_t temp_lo, temp_hi, rh_lo, rh_hi; /* tenths */
} TrLimits;
typedef struct {
    uint32_t id, elapsed_ms;
    TrFix departure, arrival;
    TrLimits limits;
    TrAcc base;
    uint16_t base_light;
    TrUid item;
    uint8_t profile;
    int16_t min_temp, max_temp, min_rh, max_rh;
    uint32_t counts[TR_KINDS], event_count, missed, samples, max_gap_us;
    uint16_t interruptions, problems;
    uint8_t signed_off, has_environment, replay_used, reserved;
} TrOrder;
typedef struct {
    uint32_t order, id, at_ms, duration_ms;
    TrFix fix;
    uint8_t kind, flags;
    int16_t peak; /* impact = peak vector magnitude in mg, others = worst value */
    int16_t threshold;
    uint16_t reserved;
} TrEvent;
typedef struct {
    uint32_t order, event, center;
    TrAcc samples[TR_WAVE_LEN];
} TrWave;
typedef union {
    TrOrder order;
    TrBindings bindings;
    TrEvent event;
    TrPoint point;
    const TrWave *wave;
} TrPayload;
typedef struct {
    uint32_t order;
    uint8_t kind;
    TrPayload data;
} TrWrite;
typedef bool (*TrEmit)(void *context, const TrWrite *write);

typedef struct {
    uint32_t seq, ms, gap_us;
    TrAcc acc;
    int16_t light, temp, rh;
    TrFix fix;
} TrRaw;
typedef struct {
    uint32_t run; /* changes on resume as well as on a new order */
    TrLimits limits;
    TrAcc base;
    uint16_t base_light;
} TrControl;
typedef struct {
    TrRaw raw;
    uint32_t run;
    int16_t tilt_deg, magnitude;
    uint8_t started, ended, lost, active;
    uint32_t since[TR_KINDS], until[TR_KINDS];
    int16_t peaks[TR_KINDS];
    TrFix at[TR_KINDS];
} TrFrame;
typedef struct {
    uint32_t since, last, relaxed;
    int16_t peak;
    TrFix at;
    uint8_t pending, active, clearing;
} TrLatch;
typedef struct {
    uint32_t run, seq;
    TrLatch latch[TR_KINDS];
    float gx,gy,gz;
    bool have_vector;
} TrDetector;
typedef struct {
    uint32_t seq[TR_PRE];
    TrAcc history[TR_PRE];
    TrWave wave[TR_CAPTURE_SLOTS];
    uint8_t used[TR_CAPTURE_SLOTS]; /* 0 free, 1 filling, 2 writer owns */
    uint16_t cursor, count;
} TrCapture;
typedef struct {
    TrUid held;
    uint32_t last_ms;
    bool has_card;
} TrCardFilter;
typedef struct {
    TrOrder order;
    TrBindings bindings, proposed;
    TrEvent open[TR_KINDS];
    TrCapture capture;
    TrEmit emit;
    void *context;
    uint32_t next_id, run, run_start_ms, elapsed_before, countdown_ms;
    uint32_t last_save, last_fix, last_seq, alarm_until, msg_until, enroll_until;
    uint32_t auth_until, last_frame_ms, base_n;
    int32_t sum_x, sum_y, sum_z, sum_light;
    TrAcc first_base;
    uint8_t state, field, message, selected_role, active, pending_kind;
    bool enrolling, authorized, have_seq, base_moved, storage_ready;
} TrMachine;

bool tr_uid_equal(const TrUid *a,const TrUid *b);
bool tr_valid_uid(const TrUid *id);
bool tr_card_edge(TrCardFilter *filter,const TrUid *id,uint32_t ms);
TrLimits tr_profile(unsigned profile);
TrControl tr_control(const TrMachine *t);
void tr_detect(TrDetector *d,const TrControl *control,const TrRaw *raw,TrFrame *out);
void tr_init(TrMachine *t,const TrBindings *bindings,uint32_t next_id,
             const TrOrder *recovered,TrEmit emit,void *ctx);
void tr_card(TrMachine *t,const TrUid *id,uint32_t ms);
void tr_input(TrMachine *t,uint8_t key,int delta,uint32_t ms);
void tr_frame(TrMachine *t,const TrFrame *frame);
void tr_ack(TrMachine *t,uint8_t type,bool ok,const TrWave *wave,uint32_t ms);
uint32_t tr_remaining(const TrMachine *t,uint32_t ms);
uint8_t tr_message(const TrMachine *t,uint32_t ms);
bool tr_alarm(const TrMachine *t,uint32_t ms);
bool tr_valid_acc(TrAcc a);
void tr_capture_start(TrMachine *t,uint32_t event,uint32_t seq);
void tr_capture_tick(TrMachine *t,uint32_t seq,TrAcc acc);
void tr_capture_flush(TrMachine *t);

#endif
