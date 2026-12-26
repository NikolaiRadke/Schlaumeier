![Schlaumeier](logo/banner.png)

# Schlaumeier

**Ein kleiner, etwas vorlauter Sprachassistent mit E-Paper-Gesicht, für das Waveshare ESP32-S3-ePaper-1.54 V2.**

*🇬🇧 English version: [README.md](README.md)*

Du sagst „Schlaumeier“, stellst deine Frage, und der Schlaumeier antwortet über den Lautsprecher. Auf dem Display
erscheinen dabei ein Gesicht und danach die Antwort, ein Bild, ein Timer oder die nächste Bahn. Einen eigenen Server
braucht er nicht: Er hängt im WLAN und spricht direkt mit dem KI-Anbieter deiner Wahl. Bis zum Wake Word verlässt
kein Ton das Gerät.

## Was er kann

| | |
|---|---|
| **Sprechen** | Wake Word auf dem Chip, gesprochene Antworten, Rückfragen ohne Wake Word |
| **Kurzbefehle** | Sag nur „Einkaufsliste“, „Abfahrten“, „Wetter“ oder „Status“: Er zeigt es stumm an, und es zählt nicht als Frage |
| **KI-Anbieter** | OpenAI, Google Gemini oder Mistral, mit eigenem API-Key. Oder ein [eigener Anbieter](doku/Eigener-Anbieter.md), auch auf deinem Rechner zu Hause |
| **Websuche** | Schlägt nach, wenn eine Frage aktuelle Informationen braucht |
| **Startbildschirm** | Uhr, Datum, Termine, Einkaufs- und Todo-Liste, Fragen und Kosten |
| **Kalender** | Liest bis zu fünf iCal-Adressen (Google, Nextcloud, iCloud, Outlook, Müllabfuhr) |
| **Bus und Bahn** | Abfahrten an deinen Haltestellen und Verbindungen von Tür zu Tür („Wie komme ich zum Zoo?“), über [Transitous](https://transitous.org) |
| **Smart Home** | Schaltet Steckdosen, Lampen, Radios, Lautsprecher und mehr über [Home Assistant](doku/Smart-Home.md) in deinem Heimnetz |
| **Bilder** | Fotos aus der Wikipedia, eigene Bilder und ein Bilderrahmen im Ruhezustand |
| **Alltag** | Timer, Erinnerungen, Listen (Todo-Listen auch pro Person), Wetter, Notizen („Merk dir, dass ...“) |
| **Geschichten und Musik** | Spielt MP3s von einer SD-Karte (optional) und merkt sich die Stelle |
| **Skills** | Bring ihm mit einer kleinen Textdatei Neues bei, ganz ohne Programmieren. Skills können Daten aus dem Internet holen und zu festen Zeiten von selbst starten. [Schon fertig](skills): Stundenplan, Fußball, Einmaleins-Quiz, Gute-Nacht-Geschichte und Musik auf Lautsprechern |
| **Tabellen** | Zeigt Ergebnisse in Spalten, etwa die Bundesliga-Tabelle oder deinen Stundenplan |
| **Kosten im Blick** | Tageslimit und Monatskosten auf dem Display |
| **Kindersicherung** | Kindgerechte Antworten, Websuche und Wikipedia-Fotos sperrbar, Einstellungen geschützt |

Anzeige, Gespräch, Einrichtungsseite und [Anleitung](#anleitungen) gibt es auf Deutsch, Englisch, Spanisch, Französisch und Italienisch.
Bilder findest du in der [englischen Fassung](README.md#what-it-looks-like) und in der
[Anleitung](doku/Schlaumeier-Anleitung.pdf).

## Was du brauchst

- **Waveshare ESP32-S3-ePaper-1.54 V2** (ESP32-S3-PICO-1-N8R8, 8 MB Flash, 8 MB PSRAM). Die V1 mit 4 MB Flash geht
  nicht.
- Optional: ein **LiPo-Akku**. Der Ladestand steht oben rechts.
- Einen **API-Key** von OpenAI (Standard, am besten getestet), Google Gemini oder Mistral. Setz dort am besten ein
  Ausgabenlimit. Beim kostenlosen Gemini-Key darf Google deine Daten zum Training nutzen. Mit Mistral dauern die
  Antworten etwas länger. Ohne Key geht es mit [Modellen auf deinem eigenen Rechner](doku/Eigener-Anbieter.md).
- Optional: eine **microSD-Karte** mit FAT32 für [MP3s](#geschichten-und-musik). Alles andere geht auch ohne.

## Aufspielen

Du musst nichts installieren, ein Browser reicht:

1. Lade `schlaumeier.html` aus dem [neuesten Release](https://github.com/NikolaiRadke/Schlaumeier/releases/latest) herunter und
   öffne die Datei am Rechner in **Chrome**, **Edge** oder **Firefox** (ab Version 151). Firefox fragt beim ersten Mal,
   ob es ein Add-on für den USB-Zugriff installieren darf. Das musst du erlauben.
2. Schließ das Board per USB an und klick auf **Firmware aufspielen**. Die Seite lädt die fertige Firmware aus diesem
   Repo, prüft sie und schreibt sie auf das Board.
3. Mach beim [Einrichten](#einrichten) mit Schritt 3 weiter.

Steht das Board nicht in der Liste, schalte es aus, zieh das USB-Kabel ab, halte die obere Taste gedrückt und steck das
Kabel wieder ein.

### Updates

Der Schlaumeier schaut einmal am Tag nach, ob es eine neuere Version gibt. Dann sagt er es dir einmal und zeigt links oben auf dem
Startbildschirm einen kleinen Pfeil. Tipp auf die obere Taste, um das Update zu öffnen, und halte sie gedrückt, um es zu
installieren. Oder sag einfach „Update“. Das kann ein paar Minuten dauern, deine Einstellungen bleiben erhalten. Startet die neue
Version nicht, kommt die alte von selbst zurück. Ohne dich installiert er nichts.

Auch die Einrichtungsseite sagt dir beim Verbinden, wenn es eine neue Version gibt.

Er hört auf seinen Namen, „Schlaumeier“. Auf der Einrichtungsseite kannst du auch „Hallo ESP“, „Hi ESP“ oder ein eigenes
Wake Word einstellen.

## Selbst bauen

Du brauchst
[ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/v5.5.1/esp32s3/get-started/index.html) **5.5** (getestet mit
5.5.1):

    git clone https://github.com/NikolaiRadke/Schlaumeier.git
    cd Schlaumeier
    idf.py set-target esp32s3
    idf.py build
    idf.py -p /dev/ttyACM0 flash monitor

Beim ersten Build werden alle Komponenten geladen. Falls das Board nicht in den Flash-Modus geht: BOOT gedrückt
halten, kurz RESET drücken, BOOT loslassen. `idf.py flash` lässt deine Einstellungen unberührt, nur
`idf.py erase-flash` löscht sie.

## Einrichten

1. Schließ den Schlaumeier per USB an und öffne `schlaumeier.html` aus dem
   [neuesten Release](https://github.com/NikolaiRadke/Schlaumeier/releases/latest) in **Chrome**, **Edge** oder **Firefox**.
2. Klick auf **Verbinden** und wähl oben die Sprache.
3. Trag unter **Einstellungen** WLAN und API-Key ein und unter **Ort und Termine** deinen Ort.
   Für Verbindungen von der Haustür an kommt dort auch deine Adresse hin.
4. Klick auf **Einstellungen speichern** und starte den Schlaumeier neu.

Passwörter, Keys und Kalenderadressen werden nie vom Gerät zurückgelesen. Die Seite belegt den USB-Port. Trenn sie
deshalb, bevor du `idf.py flash` aufrufst.

### Kindersicherung, Passwort und Werksreset

Alle drei findest du im Reiter **Schutz**.

- Mit der **Kindersicherung** antwortet der Schlaumeier kindgerecht. Websuche und Wikipedia-Fotos sind gesperrt, bis du
  sie erlaubst, und Einstellungen lassen sich nicht mehr per Sprache ändern. Die Sperren setzt die Firmware durch. An den
  richtigen Ton hält sich das KI-Modell meistens, aber nicht garantiert.
- Ein **Passwort** sperrt die Einrichtungsseite. Verschlüsselt wird dadurch nichts (siehe [Datenschutz](#datenschutz)).
- Der **Werksreset** löscht alle Einstellungen und Daten, die Firmware bleibt. Passwort vergessen? Halte beide Tasten
  10 Sekunden lang, das Display zählt herunter.

### Skills

Mit Skills lernt der Schlaumeier Neues. Fünf fertige in fünf Sprachen liegen im Ordner [`skills`](skills).

1. Öffne auf der Einrichtungsseite den Reiter **Skills**, klick auf **Hochladen** und wähl eine Datei aus.
2. Eine einzelne Datei öffnet sich zum Anpassen. Beim Stundenplan trägst du die Fächer ein, beim Fußball deinen Verein.
   Fußball braucht außerdem die Websuche.
3. Klick auf **Speichern**. Der Skill gilt ab dem nächsten Gespräch, ein Neustart ist nicht nötig.

Mit „Skills“ zeigt er die Liste, mit „Skill Stundenplan“ startest du einen direkt. Wie du eigene schreibst, steht in
[Skills.md](doku/Skills.md).

### Todo-Listen pro Person

Trag im Reiter **Notizen** unter „Eigene Listen für“ die Namen ein, zum Beispiel „Anna, Ben“. Dann geht „Schreib Zimmer
aufräumen auf Annas Liste“, „Was muss Ben noch machen?“ oder „Anna hat das Zimmer aufgeräumt“. Aufgaben ohne Namen kommen
auf die gemeinsame Liste. Die Namen gehen mit der Frage an deinen KI-Anbieter.

### Hört er schlecht oder springt er von allein an?

Unter **Einstellungen** gibt es einen Regler für die Empfindlichkeit des Wake Words. Nach rechts hört er leichter, springt
aber öfter von allein an. Nach links ist es umgekehrt. Es gilt sofort nach dem Speichern.

### Eigenes Wake Word

Er kann auch auf ein Wort deiner Wahl hören. Das Notebook
[`wakeword/Schlaumeier_WakeWord_Training.ipynb`](wakeword/Schlaumeier_WakeWord_Training.ipynb) trainiert es in Google
Colab. Die zwei Dateien, die dabei herauskommen, lädst du im Reiter **Wake Word und Firmware** hoch und stellst das Wake
Word unter **Einstellungen** auf „eigenes“. Das geht auch mit der fertigen Firmware. Wie gut er hört, hängt vom Training ab.

## Bedienung

| | |
|---|---|
| **Etwas fragen** | „Schlaumeier“ oder die obere Taste gedrückt halten |
| **Rückfrage** | Nach dem Piep etwa 8 Sekunden lang einfach weitersprechen |
| **Kurzbefehle** | Sag nur „Bildergalerie“, „Abfahrten“, „Einkaufsliste“, „Todo-Liste“, „Termine“, „Wetter“, „Skills“ oder „Status“. Er zeigt es, ohne zu sprechen, und es zählt nicht als Frage. |
| **Fertig** | „Danke“, „Tschüss“ oder nichts sagen |
| **Obere Taste, kurz** | Nächste Seite: Termine, Listen, letzte Anzeigen; blättert auch lange Antworten um. Bei MP3s: Pause und weiter |
| **Obere Taste, lang** | Abbrechen, MP3s beenden, Alarm ausschalten, zurück zum Startbildschirm |
| **Untere Taste, 1 Sekunde** | Ausschalten. Noch einmal drücken schaltet ein. |
| **Beide Tasten, 10 Sekunden** | Werksreset mit Countdown. Loslassen bricht ab. |

Während er spricht, hört er nicht zu. Unterbrechen kannst du ihn mit der oberen Taste.

### Geschichten und Musik

Mit einer SD-Karte spielt der Schlaumeier MP3s ab. Die Karte ist nur dafür da, Einstellungen und Notizen bleiben im
Flash.

1. Nimm eine microSD-Karte mit **FAT32**. Karten bis 32 GB sind meist schon so formatiert, größere musst du umstellen.
   Steck sie ein, solange der Schlaumeier aus ist.
2. Öffne auf der Einrichtungsseite den Reiter **MP3**, wähl Dateien oder einen ganzen Ordner aus und lade sie auf die
   Karte. Dort siehst du auch, was drauf ist, und kannst es löschen. Große Sammlungen gehen schneller mit einem
   Kartenleser: Leg auf der Karte den Ordner `mp3` an und kopier alles hinein.
3. Sag „Spiel die Bremer Stadtmusikanten“, „Spiel weiter“ oder „Was kannst du abspielen?“.

Jeder Unterordner von `mp3` ist eine Geschichte, die Dateien darin laufen in der Reihenfolge ihrer Namen. Dateien direkt
in `mp3` stehen für sich. Beim Abspielen hört er **nicht** zu: Die obere Taste macht kurz gedrückt Pause und weiter,
lang gedrückt Schluss. In der Pause kannst du normal mit ihm sprechen. Timer und Erinnerungen unterbrechen die
Geschichte.

### Anleitungen

- Anleitung (PDF), auch für Kinder verständlich, mit einer Seite für die Großen:
  [Deutsch](doku/Schlaumeier-Anleitung.pdf) ·
  [English](doku/Schlaumeier-Manual-EN.pdf) ·
  [Español](doku/Schlaumeier-Manual-ES.pdf) ·
  [Français](doku/Schlaumeier-Manuel-FR.pdf) ·
  [Italiano](doku/Schlaumeier-Manuale-IT.pdf)
- [Skills](doku/Skills.md): Neues beibringen, mit [fertigen Skills](skills) in fünf Sprachen
- [KI-Modelle](doku/Modelle.md): wie er mitkommt, wenn ein Anbieter ein Modell ersetzt
- [Eigener Anbieter](doku/Eigener-Anbieter.md): andere Dienste oder Modelle zu Hause, etwa mit Ollama
- [Anbieter-Datei](doku/Anbieter.md): was hilft, wenn ein Anbieter seine Schnittstelle ändert
- [Kalender](doku/Kalender.md): woher du die iCal-Adresse bekommst
- [Smart Home](doku/Smart-Home.md): Steckdosen und Lampen schalten, mit Home Assistant
- [Bilder](doku/Bilder.md): eigene Bilder und Bilderrahmen

## Kosten

Mit `gpt-realtime-2.1-mini` von OpenAI kostet eine typische Frage (5 Sekunden Frage, 15 Sekunden Antwort) rund
0,7 US-Cent, zehn Fragen am Tag also etwa 2 Dollar im Monat. Eine Websuche kostet etwa 1 Cent extra. Nach 10 Fragen am
Tag macht er Feierabend; das Limit änderst du auf der Einrichtungsseite. Die Anzeige rechnet mit den Preisen aus
[`modelle.json`](modelle.json) und ist eine Schätzung. Es zählt die Abrechnung deines Anbieters.

## Datenschutz

- Das Wake Word erkennt der Chip selbst. Ton geht erst nach dem Wake Word oder einem Tastendruck raus.
- Danach geht deine Stimme an den gewählten KI-Anbieter, zusammen mit den letzten Wortwechseln und deinen Notizen.
  Bei einem [eigenen Anbieter](doku/Eigener-Anbieter.md) zu Hause bleibt beides in deinem Netz.
- Einmal am Tag holt er sich die [Modell-Liste](doku/Modelle.md) und die [Anbieter-Datei](doku/Anbieter.md) von GitHub und
  schaut nach einer neuen Version, ohne etwas über dich mitzuschicken.
- Adresse und Token von Home Assistant bleiben auf dem Gerät. Der KI-Anbieter sieht deine Bitte und die Antwort.
- Wetter und Ortssuche kommen von Open-Meteo, Fahrpläne von Transitous, Bilder aus der Wikipedia.
- Die Heimatadresse ist freiwillig und bleibt auf dem Gerät. Fragst du nach einer Verbindung, gehen ihre Koordinaten
  und dein Ziel an Transitous.
- WLAN-Passwort und API-Keys liegen **unverschlüsselt** im Flash. Wer das Gerät hat, kann sie auslesen.

## Mehr

Auf Englisch gibt es eine [Übersicht über den Code](doku/Code.md) und eine kurze Anleitung, wie du den Schlaumeier auf
[andere Hardware überträgst](doku/Porting.md). Quellen und Lizenzen stehen in der [englischen Fassung](README.md). Der
Schlaumeier steht unter der **GNU General Public License, Version 3 oder neuer**, siehe [LICENSE](LICENSE). Zusätzlich ist
erlaubt, ihn zusammen mit den Bibliotheken von Espressif (etwa ESP-SR) weiterzugeben. Den verbindlichen Wortlaut dieser
Ausnahme findest du in der [englischen Fassung](README.md).

💙 Wenn er dir gefällt: [Ko-fi](https://ko-fi.com/nikolairadke) · [GitHub Sponsors](https://github.com/sponsors/NikolaiRadke)
