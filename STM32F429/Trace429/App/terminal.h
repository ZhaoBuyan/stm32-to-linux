#ifndef TRACE_TERMINAL_H
#define TRACE_TERMINAL_H
#include "model.h"
void terminal_run(void);
void terminal_tick_isr(void);
void terminal_fault(void);
void terminal_device(uint16_t flag,bool up);
void terminal_loading(uint8_t flag,bool on);
const TrService *terminal_service(void);
const char *terminal_ssid(void);
const char *terminal_password(void);
void wifi_task(void *arg);
#endif
