#ifndef TRACE_INPUTS_H
#define TRACE_INPUTS_H
#include "trace.h"
typedef struct {
    uint32_t changed_ms,pressed_ms;
    uint8_t ab,raw,stable;
    int8_t quarters;
    bool held,initialized;
} Encoder;
typedef struct { uint8_t key; int8_t step; } Input;
bool input_poll(Encoder *state,uint8_t ab,bool down,uint32_t ms,Input *out);
bool dht_decode(const uint16_t edges[42],int16_t *temp,int16_t *rh);
#endif
