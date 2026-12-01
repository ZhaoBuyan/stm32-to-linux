/**
 * @file    trip_fsm.h
 * @brief   Main application state machine.
 *
 * Table driven so the transition set can be reviewed and unit tested without
 * the rest of the application. GNSS loss never leaves RECORDING/PAUSED: it is
 * tracked as a separate sub-state so the user can still open the menus.
 */
#ifndef TRIP_FSM_H
#define TRIP_FSM_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    APP_BOOT_SELFTEST = 0,
    APP_READY,
    APP_RECORDING,
    APP_PAUSED,
    APP_FINISHING,
    APP_FAULT,
    APP_STATE_COUNT
} app_state_t;

typedef enum {
    FSM_EV_INIT_OK = 0,
    FSM_EV_INIT_FAIL,
    FSM_EV_START,
    FSM_EV_PAUSE,
    FSM_EV_RESUME,
    FSM_EV_STOP,
    FSM_EV_FINISH_DONE,
    FSM_EV_FINISH_FAIL,
    FSM_EV_FLASH_ERROR,
    FSM_EV_GPS_LOST,
    FSM_EV_GPS_OK,
    FSM_EV_ERROR_CLEAR,
    FSM_EV_COUNT
} fsm_event_t;

typedef void (*fsm_action_fn)(void *ctx, app_state_t from, app_state_t to,
                              fsm_event_t ev, uint32_t now_ms);

typedef struct {
    app_state_t   state;
    uint32_t      state_since_ms;
    uint32_t      transitions;
    uint32_t      rejected;
    fsm_action_fn action;
    void         *ctx;
} trip_fsm_t;

void trip_fsm_init(trip_fsm_t *fsm, fsm_action_fn action, void *ctx, uint32_t now_ms);

/** @return true when the event caused (or was an accepted no-op for) the state */
bool trip_fsm_dispatch(trip_fsm_t *fsm, fsm_event_t ev, uint32_t now_ms);

bool trip_fsm_is_active(const trip_fsm_t *fsm);

const char *trip_fsm_state_name(app_state_t st);
const char *trip_fsm_event_name(fsm_event_t ev);

#ifdef __cplusplus
}
#endif

#endif /* TRIP_FSM_H */
