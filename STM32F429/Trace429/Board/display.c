#include "board.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

static uint16_t oled;
static uint8_t last_page[8][128];
static char lines[8][22];

/* 5 by 7, columns from left to right. Only the glyphs used on the panel. */
static const uint8_t alpha[][5]={
    {126,9,9,9,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,34,28},
    {127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},{127,8,8,8,127},
    {0,65,127,65,0},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},
    {127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},{127,9,9,9,6},
    {62,65,81,33,94},{127,9,25,41,70},{38,73,73,73,50},{1,1,127,1,1},
    {63,64,64,64,63},{31,32,64,32,31},{127,32,24,32,127},{99,20,8,20,99},
    {3,4,120,4,3},{97,81,73,69,67}
};
static const uint8_t numbers[][5]={
    {62,81,73,69,62},{0,66,127,64,0},{98,81,73,73,70},{34,65,73,73,54},
    {24,20,18,127,16},{39,69,69,69,57},{60,74,73,73,48},{1,113,9,5,3},
    {54,73,73,73,54},{6,73,73,41,30}
};
static const uint8_t marks[][5]={
    {0,0,0,0,0},{0,54,54,0,0},{8,8,8,8,8},{0,96,96,0,0},{64,32,16,8,4},
    {20,127,20,127,20},{0,0,95,0,0},{8,8,62,8,8},{34,20,8,0,0},
    {99,19,8,100,99},{20,20,20,20,20},{64,64,64,64,64},{2,1,81,9,6}
};
static const uint8_t *glyph(char c) {
    if (c>='a' && c<='z') c=(char)(c-'a'+'A');
    if (c>='A' && c<='Z') return alpha[c-'A'];
    if (c>='0' && c<='9') return numbers[c-'0'];
    const char *chars=" :-./#!+>%=_?";
    const char *found=strchr(chars,c);
    return marks[found?(unsigned)(found-chars):0];
}
static bool commands(uint8_t *s,unsigned n) {
    return HAL_I2C_Mem_Write(&hi2c2,oled,0,I2C_MEMADD_SIZE_8BIT,s,(uint16_t)n,12)==HAL_OK;
}
bool screen_init(void) {
    oled=0x3cu<<1;
    if (HAL_I2C_IsDeviceReady(&hi2c2,oled,2,5)!=HAL_OK) {
        oled=0x3du<<1;
        if (HAL_I2C_IsDeviceReady(&hi2c2,oled,2,5)!=HAL_OK) return false;
    }
    uint8_t init[]={0xae,0xd5,0x80,0xa8,0x3f,0xd3,0x00,0x40,0x8d,0x14,0x20,0x02,
                    0xa1,0xc8,0xda,0x12,0x81,0x65,0xd9,0xf1,0xdb,0x40,0xa4,0xa6,0xaf};
    memset(last_page,0xff,sizeof(last_page));
    return commands(init,sizeof(init));
}
static void line(unsigned row,const char *fmt,...) {
    va_list ap;
    va_start(ap,fmt);
    vsnprintf(lines[row],sizeof(lines[row]),fmt,ap);
    va_end(ap);
}
static bool flush(void) {
    uint8_t buf[128];
    for (unsigned i=0;i<8;i++) {
        memset(buf,0,sizeof(buf));
        for (unsigned k=0;k<21 && lines[i][k];k++)
            memcpy(buf+1+k*6,glyph(lines[i][k]),5);
        if (i==0||i==7) for (unsigned j=0;j<128;j++) buf[j]^=0xff;
        if (!memcmp(last_page[i],buf,sizeof(buf))) continue;
        uint8_t pos[]={(uint8_t)(0xb0u+i),0,0x10};
        if (!commands(pos,3)) return false;
        if (HAL_I2C_Mem_Write(&hi2c2,oled,0x40,I2C_MEMADD_SIZE_8BIT,buf,128,40)!=HAL_OK) return false;
        memcpy(last_page[i],buf,128);
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    return true;
}
static const char *ok(unsigned v) { return v?"OK":"--"; }
static void fixed(char *s,int v) {
    if (v==TR_NA) {strcpy(s,"--");return;}
    int a=v<0?-v:v;
    snprintf(s,9,"%s%d.%d",v<0?"-":"",a/10,a%10);
}
static void config_page(const TrStatus *s) {
    const TrLimits *p=&s->order.limits;
    static const char *const labels[]={"PROFILE","SHOCK MG","TILT DEG","HOLD SEC","MIN TEMP C","MAX TEMP C",
                                       "MIN RH %","MAX RH %","LIGHT DELTA"};
    int v[]={0,p->shock_mg,p->tilt_deg,p->tilt_seconds,p->temp_lo/10,p->temp_hi/10,p->rh_lo/10,p->rh_hi/10,p->light_delta};
    line(1,"ITEM  %s",s->order.profile?"GENERAL":"INSTRUMENT");
    line(2,"---------------------");
    line(3,">%s  %d/9",labels[s->field],s->field+1);
    if (s->field) line(4,"    %d",v[s->field]);
    else line(4,"    %s",s->order.profile?"GENERAL":"INSTRUMENT");
    line(5,"TURN EDIT  PUSH NEXT");
    line(6,"HOLD TO CANCEL");
    line(7,"ADMIN CARD TO SEAL");
}

bool screen_draw(const TrStatus *s,const TrCatalog *cat,unsigned page,
                 const char *ssid,const char *password) {
    static const char *const states[]={"READY","SETUP","SEAL","SAVING","TRANSIT","CLOSING",
                                       "SIGNED","RESUME?","SAVING","SAVE ERROR"};
    static const char *const roles[]={"ADMIN","ITEM A","ITEM B"};
    static const char *const notes[]={"","UNKNOWN CARD","TAP ITEM / HOLD BIND","TAP ADMIN FIRST",
        "CHECK IMU / RESEAL","CHECK FLASH","PRESENT NEW CARD","UID ALREADY USED","SAVED",
        "PAIR ADMIN + ITEM","CARD SAVED","SAVING...","HOLD TO BIND","NOT AVAILABLE","TAP ADMIN TO RESUME",
        "REMOVE CARD","LOG LIMIT"};
    memset(lines,0,sizeof(lines));
    line(0,"%s #%lu",states[s->phase],(unsigned long)(s->order.id?s->order.id:s->next_id));
    const TrOrder *o=&s->order;
    if (s->enrolling) {
        line(1,"REGISTER CARD");line(3,"ROLE   %s",roles[s->role]);
        line(5,"ONE CARD AT A TIME");line(6,"PUSH TO CANCEL");
    } else if (s->phase==TR_DRAFT) {
        config_page(s);
    } else if (s->phase==TR_COUNTING) {
        line(2," CLOSE LID   %lu S",(unsigned long)((s->countdown+999u)/1000u));
        line(4," KEEP STILL");line(5," LIGHT  %d",s->light);line(7,"HOLD TO CANCEL");
    } else if (page==1) {
        line(0,"02  SYSTEM    %s",BOARD_STOCK?"EBF":"REV B");
        line(1,"IMU %s     ADC %s",ok(s->devices&DEV_IMU),ok(s->devices&DEV_LIGHT));
        line(2,"DHT %s    RFID %s",ok(s->devices&DEV_DHT),ok(s->devices&DEV_RFID));
        line(3,"GPS %s    WIFI %s",ok(s->devices&DEV_GPS),ok(s->devices&DEV_WIFI));
        line(4,"NOR %s     %06lX",ok(s->devices&DEV_FLASH),(unsigned long)s->flash_jedec);
        line(5,"PAGES %u   BAD %u",s->log_used,s->log_bad);
        line(6,"MISSED %lu",(unsigned long)o->missed);
        line(7,"PUSH  NETWORK");
    } else if (page==2) {
        line(0,"03  LOCAL HOTSPOT");
        line(1,"%s",(s->devices&DEV_WIFI)?"ONLINE":"WAIT FOR ESP-AT");
        line(2,"SSID");line(3,"%s",ssid);
        line(4,"PASSWORD");line(5,"%s",password[0]?password:"DISABLED");
        line(6,"HTTP://192.168.4.1");line(7,"PUSH  HISTORY");
    } else if (page==3) {
        line(0,"04  RECORDS");
        for (unsigned k=0;k<cat->count;k++) {
            const TrOrder *x=&cat->entries[k].order;
            line(k+1,"#%lu %s EVT %lu",(unsigned long)x->id,x->signed_off?"DONE":"OPEN",(unsigned long)x->event_count);
        }
        if (!cat->count) line(2,"NO RECORDS");
        line(6,"WEB FOR DETAILS");line(7,"PUSH  HOME");
    } else if (s->phase==TR_RECOVER || s->phase==TR_STORE_FAILED) {
        line(2,s->phase==TR_RECOVER?"POWER LOSS DETECTED":"SIGN NOT SAVED");
        line(3,"TIME %lu S",(unsigned long)(o->elapsed_ms/1000u));
        line(4,"EVENTS %lu",(unsigned long)o->event_count);
        line(6,"SCAN ADMIN CARD");
        line(7,s->phase==TR_RECOVER?"CONTINUE TRIP":"RETRY SAVE");
    } else if (s->phase==TR_EMPTY) {
        line(1,"IMU %s DHT %s TAG %s",ok(s->devices&DEV_IMU),ok(s->devices&DEV_DHT),ok(s->devices&DEV_RFID));
        line(2,"NOR %s  WLAN %s",ok(s->devices&DEV_FLASH),ok(s->devices&DEV_WIFI));
        line(3,"ADM %s A %s B %s",ok(s->bound&1),ok(s->bound&2),ok(s->bound&4));
        line(4,"BIND  %s",roles[s->role]);
        line(5,"TURN ROLE  HOLD SET");
        line(6,(s->bound&6)?"TAP ITEM TO START":"PAIR ADMIN THEN ITEM");
        line(7,"PUSH  DIAGNOSTICS");
    } else {
        char a[9],b[9];fixed(a,s->temp);fixed(b,s->rh);
        line(1,"%sC   %s%%RH",a,b);
        if (s->tilt!=TR_NA) line(2,"TILT %d  ADC %d",s->tilt,s->light);
        else line(2,"TILT --   ADC %d",s->light);
        line(3,"%s  %s",s->gps.replay?"REPLAY":"GPS",s->gps.valid?"FIX":"NO FIX");
        line(4,"TIME %lu S  EVT %lu",(unsigned long)(o->elapsed_ms/1000u),(unsigned long)o->event_count);
        line(5,"HIT %lu   TILT %lu",(unsigned long)o->counts[0],(unsigned long)o->counts[1]);
        line(6,"T %lu  H %lu  BOX %lu",(unsigned long)o->counts[2],(unsigned long)o->counts[3],(unsigned long)o->counts[4]);
        line(7,s->alert?"! ALARM":o->problems?"CHECK RECORD FLAGS":o->signed_off?"SAVED / TAP ITEM":"ADMIN TO SIGN");
    }
    if (s->message && s->message<sizeof(notes)/sizeof(notes[0])) line(7,"%s",notes[s->message]);
    if (s->gps.replay && page!=2 && !s->enrolling) line(0,"REPLAY %s #%lu",states[s->phase],(unsigned long)o->id);
    return flush();
}
