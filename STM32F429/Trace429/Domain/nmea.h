#ifndef TRACE_NMEA_H
#define TRACE_NMEA_H
#include "trace.h"
#define TR_NMEA_MAX 100
typedef struct {
    TrFix last;
    uint32_t fix_ms, utc_ms, sentences, rejected;
    uint32_t replay_ms;
    bool playback;
} TrGps;

bool gps_sentence(TrGps *gps,const char *line,uint32_t now,bool replay);
void gps_live(TrGps *gps);
TrFix gps_snapshot(TrGps *gps,uint32_t now);

#endif
