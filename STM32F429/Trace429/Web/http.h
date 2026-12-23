#ifndef TRACE_HTTP_H
#define TRACE_HTTP_H
#include "model.h"
typedef bool (*HttpSend)(void *ctx,const void *bytes,size_t n);
typedef struct {
    HttpSend send;
    void *arg;
    uint8_t buffer[1152];
    size_t used;
    bool ok;
    TrWave wave;
    TrStatus live;
    TrCatalog catalog;
} HttpWriter;
extern const unsigned char trace_html[];
extern const size_t trace_html_len;
bool http_serve(HttpWriter *w,const TrService *svc,const char *path,HttpSend sink,void *ctx);
#endif
