#ifndef TEST_UTIL_H
#define TEST_UTIL_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern int g_checks;
extern int g_fails;

#define CHECK(cond)                                                              \
    do {                                                                         \
        g_checks++;                                                              \
        if (!(cond)) {                                                           \
            g_fails++;                                                           \
            printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);             \
        }                                                                        \
    } while (0)

#define CHECK_EQ_I(a, b)                                                         \
    do {                                                                         \
        long long va_ = (long long)(a);                                          \
        long long vb_ = (long long)(b);                                          \
        g_checks++;                                                              \
        if (va_ != vb_) {                                                        \
            g_fails++;                                                           \
            printf("  FAIL %s:%d  %s (%lld) != %s (%lld)\n", __FILE__, __LINE__, \
                   #a, va_, #b, vb_);                                            \
        }                                                                        \
    } while (0)

#define CHECK_NEAR(a, b, tol)                                                    \
    do {                                                                         \
        double va_ = (double)(a);                                                \
        double vb_ = (double)(b);                                                \
        g_checks++;                                                              \
        if (!((va_ - vb_) <= (tol) && (vb_ - va_) <= (tol))) {                   \
            g_fails++;                                                           \
            printf("  FAIL %s:%d  %s (%.4f) !~ %s (%.4f)\n", __FILE__, __LINE__, \
                   #a, va_, #b, vb_);                                            \
        }                                                                        \
    } while (0)

#define CHECK_STR(a, b)                                                          \
    do {                                                                         \
        const char *sa_ = (a);                                                   \
        const char *sb_ = (b);                                                   \
        g_checks++;                                                              \
        if ((sa_ == NULL) || (sb_ == NULL) || (strcmp(sa_, sb_) != 0)) {         \
            g_fails++;                                                           \
            printf("  FAIL %s:%d  \"%s\" != \"%s\"\n", __FILE__, __LINE__,       \
                   sa_ != NULL ? sa_ : "(null)", sb_ != NULL ? sb_ : "(null)");  \
        }                                                                        \
    } while (0)

void test_time(void);
void test_nmea(void);
void test_protocol(void);
void test_stats(void);
void test_fsm(void);
void test_services(void);
void test_storage(void);
void test_ui(void);
void test_app(void);
void test_sensors(void);

#endif /* TEST_UTIL_H */
