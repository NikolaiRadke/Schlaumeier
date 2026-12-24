#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include "gfx.h"
#include "ui.h"
#include "lang.h"
#include "config.h"
#include "usage.h"

#include "x.h"
static int EN,EV,TODO;
config_t g_cfg;
static usage_t U = { .questions_today = 3, .cost_today = 0.021f, .cost_month = 0.42f, .tokens_month = 48000 };
const usage_t *usage_get(void){ return &U; }
int tools_timer_left(void){ return -1; }
bool battery_present(void){return true;} int battery_percent(void){return 70;}
char *storage_read(const char *n, size_t *l){ if(EN){ if(!strcmp(n,"liste.txt")) return strdup("Milk\nApples\nCocoa\nBread\n"); if(!strcmp(n,"todo.txt")&&TODO) return strdup("Fix the bike\nTaxes\n");} else {if(!strcmp(n,"liste.txt")) return strdup("Milch\nÄpfel\nKakao\nBrot\n");} return NULL; }
int cal_upcoming(time_t now, char l[][64], int max){ if(!EV) return 0; const char*e[]={"16:30 Dentist","Tomorrow: Recycling","Thu 18:00 Dinner with Grandma"}; for(int i=0;i<3&&i<max;i++) strcpy(l[i],e[i]); return 3;}
bool storage_ok(void){return true;} int storage_list(const char*d,char n[][40],int m){return 0;} bool storage_remove(const char*n){return true;} int esp_qrcode_get_size(void*q){return 0;} bool esp_qrcode_get_module(void*q,int x,int y){return 0;} int esp_qrcode_generate(esp_qrcode_config_t*c,const char*t){return 0;} void epd_show(const uint8_t*b,bool f){}
static void dump(const char *name){
  char fn[64]; snprintf(fn,64,"out/%s.pbm",name); FILE*f=fopen(fn,"wb");
  fprintf(f,"P4\n200 200\n"); uint8_t *b=gfx_buffer(); for(int i=0;i<5000;i++){ fputc(~b[i]&0xff,f);} fclose(f);
}
static void row(dep_row_t *r, const char *line, const char *dest, int min, time_t now){
  memset(r,0,sizeof(*r)); strcpy(r->line,line); strcpy(r->dest,dest); r->t = now + min*60 + 10; dep_format_when(r, now);
}
static void leg(route_trip_t *t, const char *line, const char *from, const char *to, int dep, int arr){
  route_leg_t *l=&t->leg[t->n++]; memset(l,0,sizeof(*l)); strcpy(l->line,line); strcpy(l->from,from); strcpy(l->to,to); l->delay=-1; l->dep=t->dep+dep*60; l->arr=t->dep+arr*60;
  t->arr=l->arr;
}
// Beispiel: vom Alexanderplatz zum Zoo
static void route(const char *to, const char *out){
  static route_t r; memset(&r,0,sizeof(r)); strcpy(r.to,to); r.n=3;
  struct tm d={.tm_year=126,.tm_mon=11,.tm_mday=23,.tm_hour=16,.tm_min=4,.tm_isdst=-1};
  for(int i=0;i<3;i++) r.trip[i].dep=mktime(&d)+i*600;
  leg(&r.trip[0],"","","",0,4); leg(&r.trip[0],"S5","S+U Alexanderplatz Bhf","S+U Zoologischer Garten Bhf",4,16); leg(&r.trip[0],"","","",16,20);
  ui_show_route(&r); dump(out);
}
static void photo(const char *path, const char *title, const char *out){
  FILE *f=fopen(path,"rb"); int w,h; if(!f||fscanf(f,"P5 %d %d 255",&w,&h)!=2) return; fgetc(f);
  uint8_t *g=malloc(w*h); fread(g,1,w*h,f); fclose(f); ui_show_image(title,g,w,h); dump(out); free(g);
}
static void english(void){
  EN=1; strcpy(g_cfg.sprache,"en"); time_t now=time(NULL);
  ui_idle(); dump("en_idle_list");
  EV=1; TODO=1; ui_idle(); dump("en_idle");
  ui_show_sheet(SHEET_EVENTS); dump("en_events"); ui_show_sheet(SHEET_SHOP); dump("en_shopping");
  EV=0; TODO=0;
  ui_face(FACE_LISTENING,LISTEN_TXT); dump("en_listening");
  ui_face(FACE_THINKING,"One moment…"); dump("en_thinking");
  ui_answer("A blue whale is as long as two buses in a row. It is the largest animal in the world!", true); dump("en_answer");
  ui_show_timer("Eggs",272,420); dump("en_timer");
  ui_show_number("Conversion","42.195","kilometres","Exactly one marathon."); dump("en_number");
  const char *l[]={"Boil the water","Add pasta, 9 minutes","Drain","Add sauce, done"}; ui_show_list("Pasta",l,4); dump("en_list");
  ui_show_alarm("Reminder","Hang up the laundry!"); dump("en_alarm");
  photo("katze.pgm","Cat","en_photo"); ui_show_usage(); dump("en_usage"); ui_limit(); dump("en_limit"); ui_sleep(); dump("en_sleep");
  wx_t w={0}; strcpy(w.ort,"Berlin"); w.temp=3; w.icon=ICON_SCHNEE; strcpy(w.beschreibung,"Light snow"); w.n_days=3;
  wx_day_t d0={"Today",ICON_SCHNEE,-1,3,70}, d1={"Wed",ICON_TEILWEISE,0,4,20}, d2={"Thu",ICON_SONNE,-2,2,5}; w.days[0]=d0;w.days[1]=d1;w.days[2]=d2;
  ui_show_weather(&w); dump("en_weather");
  dep_board_t b[1]; memset(b,0,sizeof b); strcpy(b[0].name,"Alexanderplatz"); b[0].n=4;
  row(&b[0].r[0],"M4","Falkenberg",2,now); row(&b[0].r[1],"M5","Hohenschönhausen",6,now); row(&b[0].r[2],"M2","Heinersdorf",9,now); row(&b[0].r[3],"M6","Hellersdorf",14,now);
  ui_show_departures(b,1); dump("en_departures");
  route("Zoo","en_route");
  ui_show_player("Town Musicians of Bremen","2 The robbers' house",2,3,754,560,false); dump("en_player");
}
int main(){
  g_cfg.tageslimit=10; g_cfg.budget_monat=3; strcpy(g_cfg.ort_name,"Berlin");
  ui_init();
  ui_idle(); dump("idle");
  ui_face(FACE_IDLE,NULL); dump("face_idle");
  ui_face(FACE_LISTENING,"Ich höre…"); dump("listening");
  ui_face(FACE_THINKING,"Moment…"); dump("thinking");
  ui_face(FACE_SPEAKING,NULL); dump("speaking");
  ui_face(FACE_SLEEPING,NULL); dump("sleeping");
  ui_face(FACE_SAD,NULL); dump("sad");
  ui_answer("Ein Blauwal ist so lang wie zwei Busse hintereinander. Er ist das größte Tier der Welt!", true); dump("answer");
  ui_answer("Der Mond ist etwa 384.000 Kilometer von der Erde entfernt. Licht braucht für diese Strecke etwas mehr als eine Sekunde. Ein Auto, das ohne Pause mit 100 km/h fährt, wäre ungefähr fünf Monate unterwegs. Die Astronauten von Apollo 11 brauchten 1969 etwa drei Tage bis zum Mond. Der Mond entfernt sich übrigens jedes Jahr um knapp vier Zentimeter von der Erde. Vor sehr langer Zeit war er der Erde also viel näher als heute. Damals sah er am Himmel deutlich größer aus.", false); dump("pages");
  ui_show_timer("Zähneputzen",50,120); dump("timer");
  ui_show_alarm("Erinnerung","Hausaufgaben machen!"); dump("alarm");
  wx_t w={0}; strcpy(w.ort,"Berlin"); w.temp=3; w.icon=ICON_SCHNEE; strcpy(w.beschreibung,"Leichter Schnee"); w.n_days=3;
  wx_day_t d0={"Heute",ICON_SCHNEE,-1,3,70}, d1={"Mo",ICON_TEILWEISE,0,4,20}, d2={"Di",ICON_SONNE,-2,2,5}; w.days[0]=d0;w.days[1]=d1;w.days[2]=d2;
  ui_show_weather(&w); dump("wetter");
  time_t now = time(NULL);
  dep_board_t b[2]; memset(b,0,sizeof b);
  strcpy(b[0].name,"Alexanderplatz"); b[0].n=4;
  row(&b[0].r[0],"M4","Falkenberg",2,now); row(&b[0].r[1],"M5","Hohenschönhausen",6,now);
  row(&b[0].r[2],"M2","Heinersdorf",9,now); row(&b[0].r[3],"M6","Hellersdorf",14,now);
  strcpy(b[1].name,"Hackescher Markt"); b[1].n=4;
  row(&b[1].r[0],"M1","Rosenthal Nord",3,now); row(&b[1].r[1],"M4","Falkenberg",7,now);
  row(&b[1].r[2],"M5","Zingster Str.",11,now); row(&b[1].r[3],"M1","Niederschönhausen",16,now);
  ui_show_departures(b,2); dump("abfahrten");
  route("Zoo","verbindung");
  photo("katze.pgm","Katze","bild");
  ui_limit(); dump("limit");
  ui_quiet(7); dump("ruhe");
  ui_error("Keine Verbindung. Versuch es gleich noch mal."); dump("fehler");
  ui_low_battery(14); dump("akku");
  ui_show_player("Die Bremer Stadtmusikanten","2 Das Räuberhaus",2,3,754,560,false); dump("hoeren");
  ui_show_player("Die Bremer Stadtmusikanten","2 Das Räuberhaus",2,3,754,560,true); dump("pause"); ui_upload(); dump("hochladen");
  ui_reset_countdown(7); dump("werksreset"); ui_reset_running(); dump("werksreset_laeuft");
  ui_sleep(); dump("gutenacht");
  english();
  return 0;
}
int64_t fake_now = 0;
const char *wake_word_name(void){ return "Schlaumeier"; }
void vTaskDelay(int t){}
bool storage_write_bin(const char *n, const void *d, size_t l){ return true; }
