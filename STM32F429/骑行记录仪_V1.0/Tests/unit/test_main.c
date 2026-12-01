#include <stdio.h>

#include "test_util.h"

int g_checks = 0;
int g_fails = 0;

typedef struct {
    const char *name;
    void (*fn)(void);
} suite_t;

static const suite_t k_suites[] = {
    {"services", test_services},
    {"time", test_time},
    {"nmea", test_nmea},
    {"protocol", test_protocol},
    {"stats", test_stats},
    {"fsm", test_fsm},
    {"storage", test_storage},
    {"ui", test_ui},
    {"app", test_app},
    {"sensors", test_sensors},
};

int main(void)
{
    unsigned i;
    int before;

    printf("BikeComputer host unit tests\n");
    printf("----------------------------\n");
    for (i = 0U; i < (unsigned)(sizeof(k_suites) / sizeof(k_suites[0])); i++) {
        before = g_fails;
        printf("[ RUN  ] %s\n", k_suites[i].name);
        k_suites[i].fn();
        printf("[ %s ] %s\n\n", (g_fails == before) ? " OK " : "FAIL", k_suites[i].name);
    }
    printf("----------------------------\n");
    printf("checks: %d, failures: %d\n", g_checks, g_fails);
    if (g_fails == 0) {
        printf("RESULT: PASS\n");
        return 0;
    }
    printf("RESULT: FAIL\n");
    return 1;
}
