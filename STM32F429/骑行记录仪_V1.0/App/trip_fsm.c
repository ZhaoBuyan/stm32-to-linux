#include "trip_fsm.h"

#include <stddef.h>

typedef struct {
    uint8_t  from;
    uint8_t  event;
    uint8_t  to;
} fsm_row_t;

/* Every accepted transition of the product. Rows with from == to are
 * informational events that must not kick the user out of the current page. */
static const fsm_row_t k_rows[] = {
    {APP_BOOT_SELFTEST, FSM_EV_INIT_OK,      APP_READY},
    {APP_BOOT_SELFTEST, FSM_EV_INIT_FAIL,    APP_FAULT},

    {APP_READY,         FSM_EV_START,        APP_RECORDING},

    {APP_RECORDING,     FSM_EV_PAUSE,        APP_PAUSED},
    {APP_RECORDING,     FSM_EV_STOP,         APP_FINISHING},
    {APP_RECORDING,     FSM_EV_FLASH_ERROR,  APP_FAULT},

    {APP_PAUSED,        FSM_EV_RESUME,       APP_RECORDING},
    {APP_PAUSED,        FSM_EV_STOP,         APP_FINISHING},
    {APP_PAUSED,        FSM_EV_FLASH_ERROR,  APP_FAULT},

    {APP_FINISHING,     FSM_EV_FINISH_DONE,  APP_READY},
    {APP_FINISHING,     FSM_EV_FINISH_FAIL,  APP_READY},

    {APP_FAULT,         FSM_EV_ERROR_CLEAR,  APP_READY},

    /* GNSS health never changes the trip state. */
    {APP_BOOT_SELFTEST, FSM_EV_GPS_LOST,     APP_BOOT_SELFTEST},
    {APP_BOOT_SELFTEST, FSM_EV_GPS_OK,       APP_BOOT_SELFTEST},
    {APP_READY,         FSM_EV_GPS_LOST,     APP_READY},
    {APP_READY,         FSM_EV_GPS_OK,       APP_READY},
    {APP_RECORDING,     FSM_EV_GPS_LOST,     APP_RECORDING},
    {APP_RECORDING,     FSM_EV_GPS_OK,       APP_RECORDING},
    {APP_PAUSED,        FSM_EV_GPS_LOST,     APP_PAUSED},
    {APP_PAUSED,        FSM_EV_GPS_OK,       APP_PAUSED},
    {APP_FINISHING,     FSM_EV_GPS_LOST,     APP_FINISHING},
    {APP_FINISHING,     FSM_EV_GPS_OK,       APP_FINISHING},
    {APP_FAULT,         FSM_EV_GPS_LOST,     APP_FAULT},
    {APP_FAULT,         FSM_EV_GPS_OK,       APP_FAULT},
};

static const char *const k_state_names[APP_STATE_COUNT] = {
    "BOOT_SELFTEST", "READY", "RECORDING", "PAUSED", "FINISHING", "FAULT"
};

static const char *const k_event_names[FSM_EV_COUNT] = {
    "INIT_OK", "INIT_FAIL", "START", "PAUSE", "RESUME", "STOP",
    "FINISH_DONE", "FINISH_FAIL", "FLASH_ERROR", "GPS_LOST", "GPS_OK",
    "ERROR_CLEAR"
};

void trip_fsm_init(trip_fsm_t *fsm, fsm_action_fn action, void *ctx, uint32_t now_ms)
{
    fsm->state = APP_BOOT_SELFTEST;
    fsm->state_since_ms = now_ms;
    fsm->transitions = 0U;
    fsm->rejected = 0U;
    fsm->action = action;
    fsm->ctx = ctx;
}

bool trip_fsm_dispatch(trip_fsm_t *fsm, fsm_event_t ev, uint32_t now_ms)
{
    uint32_t i;

    if ((uint32_t)ev >= (uint32_t)FSM_EV_COUNT) {
        fsm->rejected++;
        return false;
    }
    for (i = 0U; i < (uint32_t)(sizeof(k_rows) / sizeof(k_rows[0])); i++) {
        const fsm_row_t *r = &k_rows[i];

        if ((r->from == (uint8_t)fsm->state) && (r->event == (uint8_t)ev)) {
            app_state_t from = fsm->state;

            fsm->state = (app_state_t)r->to;
            if (fsm->state != from) {
                fsm->state_since_ms = now_ms;
                fsm->transitions++;
            }
            if (fsm->action != NULL) {
                fsm->action(fsm->ctx, from, fsm->state, ev, now_ms);
            }
            return true;
        }
    }
    fsm->rejected++;
    return false;
}

bool trip_fsm_is_active(const trip_fsm_t *fsm)
{
    return (fsm->state == APP_RECORDING) || (fsm->state == APP_PAUSED);
}

const char *trip_fsm_state_name(app_state_t st)
{
    if ((uint32_t)st >= (uint32_t)APP_STATE_COUNT) {
        return "?";
    }
    return k_state_names[st];
}

const char *trip_fsm_event_name(fsm_event_t ev)
{
    if ((uint32_t)ev >= (uint32_t)FSM_EV_COUNT) {
        return "?";
    }
    return k_event_names[ev];
}
