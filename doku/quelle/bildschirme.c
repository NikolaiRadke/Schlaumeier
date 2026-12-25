// Zeichnet die Bildschirme fuer Anleitung (je Sprache) und README mit dem echten ui.c. Aufruf ueber bauen.sh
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
#include "todo.h"

#include "x.h"
static int EV,TODO;
config_t g_cfg;
static usage_t U = { .questions_today = 3, .cost_today = 0.021f, .cost_month = 0.42f, .tokens_month = 48000 };
const usage_t *usage_get(void){ return &U; }
int tools_timer_left(void){ return -1; }
bool update_available(char *v, size_t n){ return false; }
bool battery_present(void){return true;} int battery_percent(void){return 70;}
// Feste Uhrzeit (Donnerstag, 24.12.2026, 17:22), damit sich die Bilder nicht bei jedem Bauen aendern
time_t time(time_t *t){ struct tm d={.tm_year=126,.tm_mon=11,.tm_mday=24,.tm_hour=17,.tm_min=22,.tm_isdst=-1}; time_t v=mktime(&d); if(t) *t=v; return v; }
char *storage_read(const char *n, size_t *l){
  if(!strcmp(n,"liste.txt")) return strdup(T("Milch\nÄpfel\nKakao\nBrot\n","Milk\nApples\nCocoa\nBread\n","Leche\nManzanas\nCacao\nPan\n","Lait\nPommes\nCacao\nPain\n","Latte\nMele\nCacao\nPane\n"));
  if(!strcmp(n,"todo.txt")&&TODO) return strdup("Fix the bike\nTaxes\n");
  return NULL; }
#ifndef REAL_TODO
void people_get(people_t *p){ p->n=0; }
char *todo_lines(int who){ return storage_read("todo.txt",NULL); }
#endif
int cal_upcoming(time_t now, char l[][64], int max){ if(!EV) return 0; const char*e[]={"16:30 Dentist","Tomorrow: Recycling","Thu 18:00 Dinner with Grandma"}; for(int i=0;i<3&&i<max;i++) strcpy(l[i],e[i]); return 3;}
bool storage_ok(void){return true;} int storage_list(const char*d,char n[][40],int m){return 0;} bool storage_remove(const char*n){return true;} int esp_qrcode_get_size(void*q){return 0;} bool esp_qrcode_get_module(void*q,int x,int y){return 0;} int esp_qrcode_generate(esp_qrcode_config_t*c,const char*t){return 0;} void epd_show(const uint8_t*b,bool f){}
static const char *PRE;   // Sprache oder "readme"
static void dump(const char *name){
  char fn[64]; snprintf(fn,64,"out/%s-%s.pbm",PRE,name); FILE*f=fopen(fn,"wb");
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
  struct tm d={.tm_year=126,.tm_mon=11,.tm_mday=24,.tm_hour=17,.tm_min=34,.tm_isdst=-1};
  for(int i=0;i<3;i++) r.trip[i].dep=mktime(&d)+i*600;
  leg(&r.trip[0],"","","",0,4); leg(&r.trip[0],"S5","S+U Alexanderplatz Bhf","S+U Zoologischer Garten Bhf",4,16); leg(&r.trip[0],"","","",16,20);
  ui_show_route(&r); dump(out);
}
static void photo(const char *path, const char *title, const char *out){
  FILE *f=fopen(path,"rb"); int w,h; if(!f||fscanf(f,"P5 %d %d 255",&w,&h)!=2) return; fgetc(f);
  uint8_t *g=malloc(w*h); fread(g,1,w*h,f); fclose(f); ui_show_image(title,g,w,h); dump(out); free(g);
}

static void timetable(void){
    const char *r[]={T("1|Ma|De|Sp|En|Ma","1|Ma|En|PE|Sc|Ma","1|Ma|Le|EF|In|Ma","1|Ma|Fr|EP|An|Ma","1|Ma|It|EM|In|Ma"),
                     T("2|Ma|De|Sp|En|De","2|Ma|En|PE|Sc|En","2|Ma|Le|EF|In|Le","2|Ma|Fr|EP|An|Fr","2|Ma|It|EM|In|It"),
                     T("3|De|Ma|Ma|Su|Mu","3|En|Ma|Ma|Hi|Mu","3|Le|Ma|Ma|CN|Mu","3|Fr|Ma|Ma|Sc|Mu","3|It|Ma|Ma|Sc|Mu"),
                     T("4|Su|Ku|De|Ma|Sp","4|Hi|Ar|En|Ma|PE","4|CN|Pl|Le|Ma|EF","4|Sc|AP|Fr|Ma|EP","4|Sc|Ar|It|Ma|EM"),
                     T("5|Mu||Ku|De|","5|Mu||Ar|En|","5|Mu||Pl|Le|","5|Mu||AP|Fr|","5|Mu||Ar|It|")};
    ui_show_table(T("Stundenplan","Timetable","Horario","Emploi du temps","Orario"),T("|Mo|Di|Mi|Do|Fr","|Mo|Tu|We|Th|Fr","|Lu|Ma|Mi|Ju|Vi","|Lu|Ma|Me|Je|Ve","|Lu|Ma|Me|Gi|Ve"),r,5);
}
static void weather(void){
  time_t now=time(NULL); struct tm t; localtime_r(&now,&t);
  wx_t w={0}; strcpy(w.ort,"Berlin"); w.temp=3; w.icon=ICON_SCHNEE; strcpy(w.beschreibung,T("Schnee","snow","nieve","neige","neve")); w.n_days=3;
  wx_day_t d[3]={{"",ICON_SCHNEE,-1,3,70},{"",ICON_TEILWEISE,0,4,20},{"",ICON_SONNE,-2,2,5}};
  strcpy(d[0].tag,T("Heute","Today","Hoy","Auj.","Oggi"));
  for(int i=0;i<3;i++){ if(i) strcpy(d[i].tag,lang_weekday_short((t.tm_wday+i)%7)); w.days[i]=d[i]; }
  ui_show_weather(&w);
}
static void departures(int n){
  time_t now=time(NULL); dep_board_t b[2]; memset(b,0,sizeof b);
  strcpy(b[0].name,"Alexanderplatz"); b[0].n=4;
  row(&b[0].r[0],"M4","Falkenberg",2,now); row(&b[0].r[1],"M5","Hohenschönhausen",6,now);
  row(&b[0].r[2],"M2","Heinersdorf",9,now); row(&b[0].r[3],"M6","Hellersdorf",14,now);
  strcpy(b[1].name,"Hackescher Markt"); b[1].n=4;
  row(&b[1].r[0],"M1","Rosenthal Nord",3,now); row(&b[1].r[1],"M4","Falkenberg",7,now);
  row(&b[1].r[2],"M5","Zingster Str.",11,now); row(&b[1].r[3],"M1","Niederschönhausen",16,now);
  ui_show_departures(b,n);
}
static const char *whale(void){ return T("Ein Blauwal ist so lang wie zwei Busse hintereinander. Er ist das größte Tier der Welt!",
  "A blue whale is as long as two buses in a row. It is the largest animal in the world!",
  "Una ballena azul es tan larga como dos autobuses seguidos. ¡Es el animal más grande del mundo!",
  "Une baleine bleue est aussi longue que deux bus à la suite. C’est le plus grand animal du monde !",
  "Una balenottera azzurra è lunga come due autobus in fila. È l’animale più grande del mondo!"); }
static void player(bool paused){
  ui_show_player(T("Die Bremer Stadtmusikanten","Town Musicians of Bremen","Los músicos de Bremen","Les musiciens de Brême","I musicanti di Brema"),
    T("2 Das Räuberhaus","2 The robbers' house","2 La casa de los ladrones","2 La maison des voleurs","2 La casa dei briganti"),2,3,754,560,paused);
}
// Alle Bilder der Anleitung in einer Sprache
static void manual(const char *l){
  PRE=l; strcpy(g_cfg.sprache,l); EV=TODO=0;
  ui_idle(); dump("idle");
  ui_face(FACE_IDLE,NULL); dump("face_idle");
  ui_face(FACE_LISTENING,LISTEN_TXT); dump("listening");
  ui_face(FACE_THINKING,T("Moment…","One moment…","Un momento…","Un instant…","Un attimo…")); dump("thinking");
  ui_face(FACE_SPEAKING,NULL); dump("speaking");
  ui_face(FACE_SLEEPING,NULL); dump("sleeping");
  ui_face(FACE_SAD,NULL); dump("sad");
  ui_answer(whale(),true); dump("answer");
  ui_answer(T("Der Mond ist etwa 384.000 Kilometer von der Erde entfernt. Licht braucht für diese Strecke etwas mehr als eine Sekunde. Ein Auto, das ohne Pause mit 100 km/h fährt, wäre ungefähr fünf Monate unterwegs. Die Astronauten von Apollo 11 brauchten 1969 etwa drei Tage bis zum Mond. Der Mond entfernt sich übrigens jedes Jahr um knapp vier Zentimeter von der Erde. Vor sehr langer Zeit war er der Erde also viel näher als heute. Damals sah er am Himmel deutlich größer aus.",
    "The Moon is about 384,000 kilometres away from the Earth. Light needs a little more than one second for this distance. A car driving at 100 km/h without a break would take about five months. In 1969 the astronauts of Apollo 11 needed about three days to reach the Moon. By the way, the Moon moves almost four centimetres further away from the Earth every year. A very long time ago it was much closer than today. Back then it looked much bigger in the sky.",
    "La Luna está a unos 384.000 kilómetros de la Tierra. La luz tarda un poco más de un segundo en recorrer esa distancia. Un coche que fuera a 100 km/h sin parar tardaría unos cinco meses. En 1969, los astronautas del Apolo 11 tardaron unos tres días en llegar a la Luna. Por cierto, la Luna se aleja de la Tierra casi cuatro centímetros cada año. Hace muchísimo tiempo estaba mucho más cerca que hoy. Entonces se veía mucho más grande en el cielo.",
    "La Lune est à environ 384 000 kilomètres de la Terre. La lumière met un peu plus d’une seconde pour parcourir cette distance. Une voiture roulant à 100 km/h sans pause mettrait environ cinq mois. En 1969, les astronautes d’Apollo 11 ont mis environ trois jours pour atteindre la Lune. D’ailleurs, la Lune s’éloigne de la Terre de presque quatre centimètres par an. Il y a très longtemps, elle était beaucoup plus proche qu’aujourd’hui. Elle paraissait alors bien plus grande dans le ciel.",
    "La Luna dista circa 384.000 chilometri dalla Terra. La luce impiega poco più di un secondo per percorrere questa distanza. Un’auto che viaggia a 100 km/h senza pause impiegherebbe circa cinque mesi. Nel 1969 gli astronauti dell’Apollo 11 impiegarono circa tre giorni per arrivare sulla Luna. Tra l’altro, la Luna si allontana dalla Terra di quasi quattro centimetri all’anno. Tantissimo tempo fa era molto più vicina di oggi. Allora in cielo sembrava molto più grande."),false); dump("pages");
  ui_show_timer(T("Zähneputzen","Brush teeth","Dientes","Dents","Denti"),50,120); dump("timer");
  ui_show_alarm(T("Erinnerung","Reminder","Recordatorio","Rappel","Promemoria"),T("Hausaufgaben machen!","Do your homework!","¡Haz los deberes!","Fais tes devoirs !","Fai i compiti!")); dump("alarm");
  weather(); dump("wetter");
  departures(2); dump("abfahrten");
  route("Zoo","verbindung");
  photo("katze.pgm",T("Katze","Cat","Gato","Chat","Gatto"),"bild");
  timetable(); dump("tabelle");
  ui_limit(); dump("limit");
  ui_quiet(7); dump("ruhe");
  ui_error(T("Kein WLAN. Ich versuche es weiter.","No Wi-Fi. I’ll keep trying.","Sin wifi. Sigo intentándolo.","Pas de Wi-Fi. Je réessaie.","Niente Wi-Fi. Continuo a provare.")); dump("fehler");
  ui_low_battery(14); dump("akku");
  player(false); dump("hoeren"); player(true); dump("pause");
  ui_reset_countdown(7); dump("werksreset");
  ui_sleep(); dump("gutenacht");
}
// Bilder fuer die README (doku/bilder), auf Englisch
static void readme(void){
  PRE="readme"; strcpy(g_cfg.sprache,"en"); EV=TODO=1;
  ui_idle(); dump("idle");
  ui_face(FACE_LISTENING,LISTEN_TXT); dump("listening");
  ui_face(FACE_THINKING,"One moment…"); dump("thinking");
  ui_answer(whale(),true); dump("answer");
  weather(); dump("weather");
  departures(1); dump("departures");
  ui_show_timer("Eggs",272,420); dump("timer");
  photo("katze.pgm","Cat","photo");
  ui_show_usage(); dump("usage");
  player(false); dump("player");
  route("Zoo","route");
  timetable(); dump("table");
}
int main(){
  setenv("TZ","CET-1CEST,M3.5.0,M10.5.0/3",1); tzset();
  g_cfg.tageslimit=10; g_cfg.budget_monat=3; strcpy(g_cfg.ort_name,"Berlin");
  ui_init();
  const char *l[]={"de","en","es","fr","it"};
  for(int i=0;i<5;i++) manual(l[i]);
  readme();
  return 0;
}
int64_t fake_now = 0;
const char *wake_word_name(void){ return lang()==LANG_DE ? "Schlaumeier" : "Hi ESP"; }
void vTaskDelay(int t){}
bool storage_write_bin(const char *n, const void *d, size_t l){ return true; }
