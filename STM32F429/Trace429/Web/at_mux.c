#include "at_mux.h"
#include <string.h>

/* AT commands and connection notifications share one serial stream. HTTP
 * bytes inside +IPD are framed by byte count, never scanned for modem replies. */
static bool ipd(AtMux *m) {
    const char *p=m->line;
    if (m->pos<8 || strncmp(p,"+IPD,",5) || p[5]<'0'||p[5]>'4'||p[6]!=',') return false;
    unsigned count=0;
    for (unsigned n=7;n<m->pos;n++) {
        if (p[n]<'0'||p[n]>'9'||count>6553u) return false;
        count=count*10u+(unsigned)(p[n]-'0');
    }
    if (count>65535u) return false;
    m->link_id=(unsigned)(p[5]-'0');
    m->remaining=count;
    m->pos=0;
    return true;
}

static void received(AtLink *link,char c) {
    static const char term[]="\r\n\r\n";
    if (link->closed || link->served || link->ready) return;
    if (!link->line_done) {
        if (c=='\r' || c=='\n') {
            link->line_done=true;
            link->url[link->length]=0;
            char *last=strrchr(link->url,' ');
            if (strncmp(link->url,"GET /",5) || !last || last<=link->url+4 ||
                (strcmp(last," HTTP/1.1") && strcmp(last," HTTP/1.0"))) link->invalid=true;
            if (!link->invalid) {
                *last=0;
                memmove(link->url,link->url+4,strlen(link->url+4)+1);
            }
        } else if ((unsigned char)c<32 || link->length+1u>=AT_URL) link->invalid=true;
        else link->url[link->length++]=c;
    }
    if (term[link->ending]==c) ++link->ending;
    else link->ending=(uint8_t)(c=='\r');
    if (link->ending==4) {
        if (link->invalid) strcpy(link->url,"/invalid");
        link->ready=true;
    }
}

void at_release(AtMux *m,unsigned id) {
    if (id<AT_LINKS) memset(&m->link[id],0,sizeof(m->link[id]));
}

AtSignal at_feed(AtMux *m,uint8_t ch) {
    if (m->remaining) {
        --m->remaining;
        received(m->link+m->link_id,(char)ch);
        return AT_NONE;
    }
    if (ch=='\r') return AT_NONE;
    if (m->ignore_line) {
        if (ch=='\n') { m->ignore_line=false; m->pos=0; }
        return AT_NONE;
    }
    if (!m->pos && ch=='>') return AT_PROMPT;
    if (!m->pos && ch==' ') return AT_NONE;
    if (ch==':' && ipd(m)) return AT_NONE;
    if (ch!='\n') {
        if (m->pos+1u>=sizeof(m->line)) m->ignore_line=true;
        else m->line[m->pos++]=(char)ch;
        return AT_NONE;
    }
    char *s=m->line;
    s[m->pos]=0;
    m->pos=0;
    if (s[0]>='0'&&s[0]<='4'&&s[1]==',') {
        unsigned id=(unsigned)(s[0]-'0');
        if (!strcmp(s+2,"CONNECT")) at_release(m,id);
        if (!strcmp(s+2,"CLOSED")) {
            at_release(m,id);
            m->link[id].closed=true;
        }
    }
    if (!strcmp(s,"OK")) return AT_OK;
    if (!strcmp(s,"SEND OK")) return AT_SENT;
    if (!strcmp(s,"ERROR")||!strcmp(s,"FAIL")||!strcmp(s,"SEND FAIL")||
        !strncmp(s,"busy",4)||!strcmp(s,"link is not valid")) return AT_FAILED;
    if (!strcmp(s,"ready")) return AT_RESET;
    return AT_NONE;
}
int at_ready(const AtMux *m) {
    for (unsigned k=0;k<AT_LINKS;++k)
        if (m->link[k].ready && !m->link[k].served && !m->link[k].closed) return (int)k;
    return -1;
}
