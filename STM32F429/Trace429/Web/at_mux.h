#ifndef TRACE_AT_MUX_H
#define TRACE_AT_MUX_H

#include <stdbool.h>
#include <stdint.h>

#define AT_LINKS 5u
#define AT_URL 120u
typedef enum { AT_NONE, AT_OK, AT_PROMPT, AT_SENT, AT_FAILED, AT_RESET } AtSignal;
typedef struct {
    char url[AT_URL];
    uint16_t length;
    uint8_t ending;
    bool line_done, ready, served, closed, invalid;
} AtLink;
typedef struct {
    AtLink link[AT_LINKS];
    char line[112];
    unsigned pos, remaining, link_id;
    bool ignore_line;
} AtMux;
AtSignal at_feed(AtMux *m,uint8_t ch);
int at_ready(const AtMux *m);
void at_release(AtMux *m,unsigned id);
#endif
