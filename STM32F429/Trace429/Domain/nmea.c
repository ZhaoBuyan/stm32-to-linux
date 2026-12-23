#include "nmea.h"
#include <string.h>

static bool digits(const char *s,size_t n,unsigned *v) {
    unsigned x=0;
    for (size_t i=0;i<n;i++) {
        if (s[i]<'0' || s[i]>'9') return false;
        x=x*10u+(unsigned)(s[i]-'0');
    }
    *v=x;
    return true;
}

static int hexval(char c) {
    if (c>='0'&&c<='9') return c-'0';
    if (c>='A'&&c<='F') return c-'A'+10;
    if (c>='a'&&c<='f') return c-'a'+10;
    return -1;
}

static bool checksum(const char *s,size_t *length) {
    if (!s || s[0]!='$') return false;
    size_t i=1;
    uint8_t sum=0;
    for (;s[i] && s[i]!='*' && i<TR_NMEA_MAX-3;i++) sum^=(uint8_t)s[i];
    if (s[i]!='*'||!s[i+1]||!s[i+2]) return false;
    int a=hexval(s[i+1]), b=hexval(s[i+2]);
    if (a<0||b<0||sum!=16*a+b) return false;
    *length=i-1;
    const char *end=s+i+3;
    if (*end=='\r') ++end;
    if (*end=='\n') ++end;
    return *end==0;
}

static bool coordinate(const char *s,const char *dir,bool latitude,int32_t *out) {
    unsigned deg=0,minutes=0,fract=0,scale=1;
    unsigned n=latitude?2:3;
    if (strlen(s)<n+2 || strlen(dir)!=1 || !digits(s,n,&deg) || !digits(s+n,2,&minutes)) return false;
    if (minutes>=60 || deg>(latitude?90u:180u)) return false;
    s+=n+2;
    if (*s) {
        if (*s++!='.'||!*s) return false;
        while (*s) {
            if (*s<'0'||*s>'9') return false;
            if (scale<10000000u) {
                fract=10u*fract+(unsigned)(*s-'0');
                scale*=10u;
            }
            ++s;
        }
    }
    if (deg==(latitude?90u:180u) && (minutes||fract)) return false;
    int32_t v=(int32_t)(deg*10000000u+(minutes*10000000u+fract*(10000000u/scale)+30u)/60u);
    if (*dir==(latitude?'S':'W')) v=-v;
    else if (*dir!=(latitude?'N':'E')) return false;
    *out=v;
    return true;
}

static bool leap(unsigned y) {return y%4==0 && (y%100!=0 || y%400==0);}
static unsigned month_days(unsigned y,unsigned m) {
    static const uint8_t days[12]={31,28,31,30,31,30,31,31,30,31,30,31};
    return days[m-1]+(unsigned)(m==2 && leap(y));
}
static bool stamp(const char *clock,const char *date,uint32_t *out) {
    unsigned h,m,s,day,mon,y;
    if (strlen(clock)<6||strlen(date)!=6) return false;
    if (!digits(clock,2,&h)||!digits(clock+2,2,&m)||!digits(clock+4,2,&s)) return false;
    if (clock[6]) {
        if (clock[6]!='.' || !clock[7]) return false;
        for (unsigned k=7;clock[k];k++) if (clock[k]<'0'||clock[k]>'9') return false;
    }
    if (!digits(date,2,&day)||!digits(date+2,2,&mon)||!digits(date+4,2,&y)) return false;
    y+=y>=80?1900u:2000u;
    if (!mon||mon>12||!day||day>month_days(y,mon)||h>23||m>59||s>59) return false;
    uint32_t days=day-1;
    for (unsigned n=1970;n<y;n++) days+=365u+(uint32_t)leap(n);
    for (unsigned n=1;n<mon;n++) days+=month_days(y,n);
    *out=days*86400u+h*3600u+m*60u+s;
    return true;
}

static void invalidate(TrFix *p) {
    p->valid=0;
    p->lat_e7=p->lon_e7=0;
}
void gps_live(TrGps *gps) {
    memset(&gps->last,0,sizeof(gps->last));
    gps->playback=false;
}

bool gps_sentence(TrGps *gps,const char *s,uint32_t ms,bool replay) {
    if (gps->playback && !replay && ms-gps->replay_ms<15000u) return false;
    if (gps->playback!=replay) gps_live(gps);
    size_t n;
    if (!checksum(s,&n)) {
        ++gps->rejected;
        if (s && strlen(s)>5 && (!strncmp(s+3,"RMC",3)||!strncmp(s+3,"GGA",3))) invalidate(&gps->last);
        return false;
    }
    char text[TR_NMEA_MAX],*field[22]={0};
    memcpy(text,s+1,n);
    text[n]=0;
    unsigned count=1;
    field[0]=text;
    for (size_t i=0;i<n && count<22;i++) if (text[i]==',') {
        text[i]=0;
        field[count++]=text+i+1;
    }
    if (strlen(field[0])!=5) return false;
    bool rmc=strcmp(field[0]+2,"RMC")==0;
    if (!rmc && strcmp(field[0]+2,"GGA")!=0) return false;
    gps->playback=replay;
    gps->last.replay=(uint8_t)replay;
    if (replay) gps->replay_ms=ms;
    invalidate(&gps->last);
    if (count<(rmc?10u:7u)) { ++gps->rejected;return false; }
    ++gps->sentences;
    if (rmc) {
        uint32_t utc;
        if (stamp(field[1],field[9],&utc)) {
            gps->last.utc=utc;
            gps->last.timed=1;
            gps->utc_ms=ms;
        } else {
            gps->last.timed=0;gps->last.utc=0;
            if (!strcmp(field[2],"A")) {++gps->rejected;return false;}
        }
        if (strcmp(field[2],"A")!=0) return true;
        if (count>12 && (*field[12]=='N'||*field[12]=='S')) return true;
    } else {
        if (strlen(field[6])!=1 || !strchr("12345",field[6][0])) return true;
    }
    unsigned a=rmc?3:2;
    int32_t lat,lon;
    if (!coordinate(field[a],field[a+1],true,&lat)||!coordinate(field[a+2],field[a+3],false,&lon)) {
        ++gps->rejected;
        return false;
    }
    gps->last.lat_e7=lat;
    gps->last.lon_e7=lon;
    gps->last.valid=1;
    gps->fix_ms=ms;
    return true;
}

TrFix gps_snapshot(TrGps *gps,uint32_t now) {
    if (gps->playback && now-gps->replay_ms>=15000u) gps_live(gps);
    if (now-gps->fix_ms>TR_GPS_TTL) invalidate(&gps->last);
    if (gps->last.timed && now-gps->utc_ms>86400000u) {
        gps->last.timed=0;
        gps->last.utc=0;
    }
    TrFix pos=gps->last;
    if (pos.timed) pos.utc+=(now-gps->utc_ms)/1000u;
    return pos;
}
