#pragma once
#include <stdbool.h>
#include "cJSON.h"

// Eigene Bilder: bilder/<id>.bin im Flash-Speicher, hochgeladen ueber die Einrichtungsseite.
// Die Seite wandelt die Fotos schon im Browser um. Aufbau einer Datei:
//   5000 Byte  fertiges Bild, 200 x 200, 1 Bit pro Punkt (wie EPD_BUF_SIZE, 1 = weiss)
//   Rest       Name in UTF-8, 1 bis PIC_NAME_MAX Byte ("Oma")
// Gezeigt werden sie auf Zuruf (Werkzeug "eigenes_bild") und im Bilderrahmen.

#define PIC_DIR       "bilder"
#define PIC_MAX       60
#define PIC_ID_MAX    24
#define PIC_NAME_MAX  63
#define PIC_RESERVE_KB 150      // so viel Speicher bleibt fuer alles andere frei

void pics_reload(void);                    // beim Start und nach Aenderungen: Namen neu einlesen
int pics_count(void);
bool pics_valid_path(const char *path);    // "bilder/<id>.bin"
bool pics_valid_size(unsigned len);
cJSON *pics_tool(void);                    // Werkzeug "eigenes_bild" (NULL, wenn keine Bilder da sind)
char *pics_tool_run(const char *name, bool *widget);
bool pics_show_next(void);                 // Bilderrahmen: naechstes Bild zeigen
