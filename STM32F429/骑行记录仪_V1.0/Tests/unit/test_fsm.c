#include "test_util.h"

#include "trip_fsm.h"

static int s_actions;
static app_state_t s_last_from;
static app_state_t s_last_to;
static fsm_event_t s_last_ev;

static void on_action(void *ctx, app_state_t from, app_state_t to, fsm_event_t ev, uint32_t now)
{
    (void)ctx;
    (void)now;
    s_actions++;
    s_last_from = from;
    s_last_to = to;
    s_last_ev = ev;
}

void test_fsm(void)
{
    trip_fsm_t fsm;

    trip_fsm_init(&fsm, on_action, NULL, 100U);
    CHECK_EQ_I(fsm.state, APP_BOOT_SELFTEST);
    CHECK_STR(trip_fsm_state_name(fsm.state), "BOOT_SELFTEST");

    /* nothing else is allowed before init */
    CHECK(!trip_fsm_dispatch(&fsm, FSM_EV_START, 110U));
    CHECK_EQ_I(fsm.state, APP_BOOT_SELFTEST);
    CHECK_EQ_I(fsm.rejected, 1);

    CHECK(trip_fsm_dispatch(&fsm, FSM_EV_INIT_OK, 120U));
    CHECK_EQ_I(fsm.state, APP_READY);
    CHECK_EQ_I(s_last_from, APP_BOOT_SELFTEST);
    CHECK_EQ_I(s_last_to, APP_READY);
    CHECK_EQ_I(s_last_ev, FSM_EV_INIT_OK);

    CHECK(trip_fsm_dispatch(&fsm, FSM_EV_START, 200U));
    CHECK_EQ_I(fsm.state, APP_RECORDING);
    CHECK(trip_fsm_is_active(&fsm));

    /* GNSS loss must not leave the recording state */
    s_actions = 0;
    CHECK(trip_fsm_dispatch(&fsm, FSM_EV_GPS_LOST, 300U));
    CHECK_EQ_I(fsm.state, APP_RECORDING);
    CHECK_EQ_I(s_actions, 1);
    CHECK_EQ_I(s_last_to, APP_RECORDING);

    CHECK(trip_fsm_dispatch(&fsm, FSM_EV_PAUSE, 400U));
    CHECK_EQ_I(fsm.state, APP_PAUSED);
    CHECK(trip_fsm_is_active(&fsm));

    /* duplicate pause is rejected */
    CHECK(!trip_fsm_dispatch(&fsm, FSM_EV_PAUSE, 410U));

    CHECK(trip_fsm_dispatch(&fsm, FSM_EV_RESUME, 500U));
    CHECK_EQ_I(fsm.state, APP_RECORDING);

    CHECK(trip_fsm_dispatch(&fsm, FSM_EV_STOP, 600U));
    CHECK_EQ_I(fsm.state, APP_FINISHING);
    CHECK(!trip_fsm_is_active(&fsm));

    CHECK(trip_fsm_dispatch(&fsm, FSM_EV_FINISH_DONE, 700U));
    CHECK_EQ_I(fsm.state, APP_READY);

    /* a flash failure during recording parks the system in FAULT */
    CHECK(trip_fsm_dispatch(&fsm, FSM_EV_START, 800U));
    CHECK(trip_fsm_dispatch(&fsm, FSM_EV_FLASH_ERROR, 900U));
    CHECK_EQ_I(fsm.state, APP_FAULT);
    CHECK(!trip_fsm_dispatch(&fsm, FSM_EV_START, 950U));
    CHECK(trip_fsm_dispatch(&fsm, FSM_EV_ERROR_CLEAR, 1000U));
    CHECK_EQ_I(fsm.state, APP_READY);

    /* a failed finish still returns to READY (the error is reported) */
    CHECK(trip_fsm_dispatch(&fsm, FSM_EV_START, 1100U));
    CHECK(trip_fsm_dispatch(&fsm, FSM_EV_STOP, 1200U));
    CHECK(trip_fsm_dispatch(&fsm, FSM_EV_FINISH_FAIL, 1300U));
    CHECK_EQ_I(fsm.state, APP_READY);

    /* boot failure goes to FAULT */
    trip_fsm_init(&fsm, NULL, NULL, 0U);
    CHECK(trip_fsm_dispatch(&fsm, FSM_EV_INIT_FAIL, 10U));
    CHECK_EQ_I(fsm.state, APP_FAULT);
    CHECK_EQ_I(fsm.state_since_ms, 10U);

    /* invalid numeric event is rejected without touching the state */
    CHECK(!trip_fsm_dispatch(&fsm, (fsm_event_t)99, 20U));
    CHECK_EQ_I(fsm.state, APP_FAULT);
}
