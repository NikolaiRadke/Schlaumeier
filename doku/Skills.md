# Skills für den Schlaumeier

*🇬🇧 English version: [Skills.en.md](Skills.en.md)*

Mit Skills bringst du dem Schlaumeier neue Fähigkeiten bei, ohne die Firmware zu ändern. Ein Skill ist eine kleine Textdatei im Speicher des Schlaumeiers. Darin steht, **wann** der Skill passt und **was** der Schlaumeier dann tun soll.

Beispiele: ein Einmaleins-Quiz, eine Gute-Nacht-Geschichte, ein Vokabeltrainer, Familienrezepte oder ein Ratespiel.

Fertige Skills in fünf Sprachen liegen im Ordner [`skills`](../skills).

## So funktioniert es

Der Schlaumeier kennt von jedem Skill nur den **Namen** und das **„Wann“**. Passt eine Bitte dazu, lädt er die Anweisungen des Skills und folgt ihnen, bis das Thema erledigt ist. Deshalb bleibt er auch mit vielen Skills schnell und günstig.

Sagst du nach dem Wake Word nur „Skills“, zeigt er die Liste der installierten Skills. Mit „Skill Einmaleins“ startest du einen direkt, der Name muss nur ungefähr stimmen.

Skills gelten ab dem nächsten Gespräch. Ein Neustart ist nicht nötig.

## Einen Skill anlegen

1. Schließ den Schlaumeier per USB an und öffne `tools/schlaumeier.html` in Chrome, Edge oder Firefox.
2. Klick auf **Verbinden** und dann auf den Reiter **Skills**.
3. Klick auf **Neu** und fülle die Felder aus:
   - **Name:** ein kurzer Titel, zum Beispiel „Gute-Nacht-Geschichte“. Der Dateiname entsteht daraus automatisch.
   - **Wann:** in welchen Situationen der Skill passt.
   - **Anweisungen:** was der Schlaumeier tun soll.
4. Klick auf **Speichern**.

Mit **Beispiel einfügen** bekommst du eine fertige Vorlage zum Abwandeln.

## Aufbau der Datei

Die Einrichtungsseite speichert jeden Skill als `skills/<dateiname>.txt`. Du kannst die Dateien auch am Rechner schreiben und über die Einrichtungsseite einspielen (siehe „Skills teilen“):

```
Name: Gute-Nacht-Geschichte
Wann: Wenn jemand eine Geschichte zum Einschlafen hören möchte.
---
Erzähl eine kurze, ruhige Gute-Nacht-Geschichte von höchstens zwei Minuten.
- Frag vorher, wer die Hauptfigur sein soll.
- Keine Spannung, keine Bösewichte, alles geht gut aus.
- Ende mit „Schlaf gut!“.
```

- Oben stehen `Name:` und `Wann:` (auf Englisch geht auch `When:`), danach eine Zeile `---`, darunter die Anweisungen.
- Dateiname: nur Kleinbuchstaben a–z, Ziffern, `_` und `-`, höchstens 24 Zeichen, Endung `.txt`.
- Speichern als UTF-8. Das macht jeder normale Texteditor.
- Im Kopf können außerdem `Zeit:`, `Daten:` und `Felder:` stehen, siehe unten.
- Grenzen: höchstens 20 Skills, jeder höchstens 8 KB.

## Ein gutes „Wann“

Am „Wann“ entscheidet der Schlaumeier, ob der Skill passt. Beschreib die Situation so, wie jemand fragen würde:

- Gut: „Wenn jemand Englisch-Vokabeln üben oder abgefragt werden möchte.“
- Zu vage: „Englisch“. Dann greift der Skill vielleicht auch bei „Wie heißt Hund auf Englisch?“.
- Zu eng: „Wenn jemand ‚Vokabeltest starten‘ sagt.“ Dann reagiert er nur auf genau diesen Satz.

## Gute Anweisungen

Schreib die Anweisungen so, als würdest du sie einem freundlichen Menschen erklären:

- **Kurze Sätze und Stichpunkte.** Eine Regel pro Zeile.
- **Ablauf beschreiben:** womit es anfängt, was nach jeder Antwort passiert, wann Schluss ist.
- **Eins nach dem anderen.** Bei Quiz und Spielen immer nur eine Frage stellen und auf die Antwort warten.
- **Fürs Zuhören schreiben.** Alles wird vorgelesen, also keine Tabellen, Links oder Emojis.
- **Zielgruppe nennen,** zum Beispiel „für ein Kind von 8 Jahren“.
- **Ende festlegen,** etwa „Nach fünf Fragen sag, wie viele richtig waren.“

Die Sprache musst du nicht festlegen: Der Schlaumeier antwortet immer in der eingestellten Sprache.

## Werkzeuge, die ein Skill nutzen kann

In den Anweisungen kannst du alle eingebauten Werkzeuge beim Namen nennen:

| Werkzeug | Wofür | Das kannst du angeben |
|---|---|---|
| `zeige_an` | Etwas auf dem Display zeigen | Art (`text`, `zahl`, `liste`, `tabelle`, `balken` oder `qr`), Titel, Inhalt |
| `bild` | Foto aus der Wikipedia | Suchbegriff |
| `eigenes_bild` | Eines deiner [eigenen Bilder](Bilder.md) | Name des Bildes |
| `abspielen` | MP3 von der SD-Karte. Danach endet das Gespräch, also ganz ans Ende damit | Titel, Kapitel; auch weiter, stopp und Liste |
| `timer` | Timer stellen, zum Beispiel für Zähneputzen oder Kochen | Dauer, Name; Dauer 0 bricht ihn ab |
| `erinnere` | Erinnerung, das Gerät klingelt dann | Tag und Uhrzeit, Text |
| `liste` | Einkaufs- oder Todo-Liste | hinzufügen, entfernen, anzeigen oder leeren; bei der Todo-Liste auch für eine Person |
| `merke`, `vergiss` | Sich dauerhaft etwas merken oder es vergessen | Notiz oder Stichwort |
| `termine` | Termine aus deinen [Kalendern](Kalender.md) lesen, die nächsten 60 Tage | Tag, Anzahl Tage, Suchwort, Kalender |
| `wetter` | Wetter an deinem Ort, heute und die nächsten zwei Tage | |
| `abfahrten` | Nächste Abfahrten von Bus und Bahn | Haltestelle, Linie; ohne Angabe deine Heimat-Haltestellen |
| `verbindung` | Weg mit Bus und Bahn von Tür zu Tür | Ziel, Start, Uhrzeit, Abfahrt oder Ankunft |
| `zuhause` | Steckdosen, Lampen und mehr schalten oder abfragen, über [Home Assistant](Smart-Home.md) | ein Satz wie „Schalte die Stehlampe ein“ |
| `suche` | Im Internet nachschlagen | Suchanfrage |
| `verbrauch` | Fragen und Kosten von heute und diesem Monat, Akkustand | |
| `lautstaerke` | Lauter, leiser oder ein fester Wert | 0 bis 100 |
| `einstellung` | Eine Einstellung dauerhaft ändern | Stimme, Persönlichkeit, Ort, Suche, Ruhezeit, Rückfrage, Haltestellen oder Heimatadresse |
| `ruhe` | Mikrofon und Wake Word ausschalten. Danach endet das Gespräch | bis zu welcher Stunde |

Manche gibt es nur, wenn das Nötige da ist: `termine` braucht einen Kalender, `zuhause` Home Assistant, `eigenes_bild` ein gespeichertes Bild, `abspielen` eine SD-Karte mit MP3s und `suche` die eingeschaltete Websuche. Bei Gemini heißt die Websuche nicht `suche`, dort schreibst du besser „such im Internet“. Die Kindersicherung sperrt `einstellung` immer und `suche` und `bild`, bis du sie erlaubst.

Eine Tabelle verlangst du mit „zeige_an, art tabelle“. Gib am besten ein Muster vor, eine Zeile je Eintrag und die Spalten mit `|` getrennt, zum Beispiel `1|8:00|Mathe`. Ein `>` am Anfang hebt eine Zeile hervor, ein `-` allein ist ein Trennstrich. Es passen höchstens 7 Spalten und 10 Zeilen, viele Spalten brauchen kurze Texte. Wird es zu breit, stehen bei bis zu drei Einträgen die Angaben unter dem Namen, sonst kürzt er. Der [Stundenplan](../skills/de/stundenplan.txt) zeigt beides. Dafür brauchst du Firmware 0.9.5 oder neuer.

Am zuverlässigsten wird eine Tabelle aus dem Internet mit `#websuche`. Steht das in der ersten Zeile der Anweisungen, führt der Schlaumeier sie selbst als Suchauftrag aus und zeigt das Ergebnis direkt an. Schreib dazu, was gesucht wird, gib ein Muster mit `Titel:` und Zeilen mit `|` vor, und sag, welche Zeile ein `>` bekommt. Vorgelesen wird danach nur das Wichtigste. So arbeitet der Skill [Fußball](../skills/de/fussball.txt).

Beispiel: „Zeig jede Aufgabe mit zeige_an auf dem Display.“ oder „Stell am Ende mit timer einen Timer über zwei Minuten.“

## Daten aus dem Internet

Manche Webseiten bieten ihre Daten so an, dass Programme sie lesen können. Steht eine solche Adresse im Kopf des Skills, lädt der Schlaumeier die Daten selbst und gibt sie der KI zusammen mit den Anweisungen. Das ist genauer als die Websuche und kostet keine Suche.

```
Name: Schulferien
Wann: Wenn jemand wissen will, wann die nächsten Ferien sind.
Daten: https://openholidaysapi.org/SchoolHolidays?countryIsoCode=DE&subdivisionCode=DE-BE&languageIsoCode=DE&validFrom={datum}&validTo={datum+200}
Felder: startDate, endDate, text
---
Sag, wann die nächsten Ferien beginnen, wie sie heißen und wie viele Tage es noch sind.
Zeig die nächsten drei Ferien mit zeige_an, art tabelle, je Zeile Name, erster und letzter Tag ohne Jahr, zum Beispiel Ostern|22.3.|2.4.
```

`DE-BE` steht für Berlin, `DE-NI` wäre Niedersachsen.

- **`Daten:`** eine Adresse mit `https://` oder `http://`, höchstens drei Zeilen davon. Der Schlaumeier liest dort nur, er schickt nichts hin.
- **`Felder:`** nur diese Felder kommen bei der KI an, mit Komma getrennt. Das hält die Antwort schnell und günstig. Ohne die Zeile kommt alles an, je Adresse höchstens 6000 Zeichen.
- **Platzhalter:** `{datum}` wird zu 2026-12-25, `{datum+7}` ist eine Woche später, dazu gibt es `{jahr}`, `{monat}` und `{tag}`.
- **`{wert}`** steht für das, wonach jemand fragt, zum Beispiel eine Postleitzahl oder ein Wort. Schreib ins „Wann“, was gemeint ist. Fehlt es, fragt der Schlaumeier nach.
- **Kalender:** Auch eine iCal-Adresse geht (`https://` oder `webcal://`). Der Schlaumeier macht daraus eine Terminliste für heute und die nächsten 13 Tage, mit Uhrzeit, Titel und Ort. Abgesagte Termine stehen mit „ENTFÄLLT“ dabei. `Felder:` gilt dafür nicht. Anders als bei den [Kalendern](Kalender.md) der Einrichtungsseite erscheinen diese Termine nicht auf dem Ruhebildschirm.
- Am besten klappt es mit JSON, einfacher Text und CSV gehen auch. Normale Webseiten eignen sich nicht, dafür ist die Websuche da.

Die KI bekommt die Daten, aber nicht die Adresse. Trotzdem gilt: Gib eine Skill-Datei nicht weiter, wenn in der Adresse ein persönlicher Schlüssel steht. Und spiel nur fremde Skills ein, deren Adressen du kennst.

## Stundenplan mit Ausfall

Steht in der ersten Zeile der Anweisungen `#stundenplan`, vergleicht der Schlaumeier deine normale Woche selbst mit dem Kalender unter `Daten:`. Er zeigt den Tag als Tabelle und sagt, was ausfällt, welche Stunden stattfinden und wann Schluss ist. Die KI liest nur noch vor. So arbeitet der Skill [Stundenplan aus dem Kalender](../skills/de/stundenplan_kalender.txt).

```
Name: Stundenplan
Wann: Wenn jemand nach dem Stundenplan, Ausfall oder dem Schulschluss fragt. Bei jeder Frage neu aufrufen.
Daten: https://example.org/meine-klasse.ics
---
#stundenplan
Montag: 08:00-09:30 Deutsch, 09:55 Mathe, 10:40 Sport
Dienstag: 08:45 Englisch, 09:30-09:45 Pausenaufsicht, 09:55 Kunst
Mittwoch: frei
```

- **Eine Zeile je Wochentag**, die Stunden mit Komma getrennt: Beginn oder Beginn und Ende, dann das Fach. Ohne Ende dauert eine Stunde 45 Minuten. 90 Minuten am Stück sind eine Doppelstunde.
- **Das Fach** schreibst du wie im Kalender. Groß- und Kleinschreibung und Leerzeichen sind egal. Steht zur selben Zeit etwas anderes im Kalender, meldet er eine Änderung.
- **Ausfall** ist, was im normalen Plan steht, aber im Kalender fehlt oder dort abgesagt ist. Alles unter 35 Minuten, zum Beispiel eine Pausenaufsicht, zeigt er nur an.
- **Fehlt ein Tag** oder ist eine Zeile nicht lesbar, sagt er das und behauptet nicht, dass nichts ausfällt. An einem freien Tag schreibst du `frei`.
- **Gefragt** wird nach heute, morgen, einem Wochentag oder einem Datum, auch weit im Voraus. Ohne Tag nimmt er den nächsten Schultag.
- Die Woche muss immer gleich sein. Pläne mit A- und B-Woche kann er nicht vergleichen. Andere Zeilen in den Anweisungen beachtet er nicht.
- Ohne `Daten:` zeigt er einfach den normalen Plan.

Dafür brauchst du Firmware 1.0 im vierten Stand oder neuer (siehe [NEWS](../NEWS.md)).

## Von selbst starten

Mit `Zeit:` meldet sich ein Skill zu festen Zeiten, ohne dass jemand fragt:

```
Name: Guten Morgen
Wann: Wenn jemand wissen will, was heute ansteht.
Zeit: Mo-Fr 07:00
---
Wünsch einen guten Morgen. Hol mit wetter das Wetter und mit abfahrten die nächsten Abfahrten.
Fass beides in höchstens drei kurzen Sätzen zusammen und sag, ob man eine Jacke oder einen Schirm braucht.
```

- So kann die Zeit aussehen: `07:00` (jeden Tag), `Mo-Fr 07:00, Sa 09:30`, `Mo, Mi 18:00`, `werktags 7 Uhr` oder `Wochenende 10:00`. Englische Tage wie `Mon-Fri` gehen auch. Höchstens sechs Uhrzeiten.
- Der Schlaumeier muss eingeschaltet sein und WLAN haben. Aus dem ausgeschalteten Zustand weckt er sich nicht.
- Läuft gerade ein Gespräch, eine Geschichte oder die Ruhezeit, wartet der Skill bis zu zehn Minuten. Danach fällt er für dieses Mal aus.
- Jeder Start zählt als eine Frage und kostet so viel wie eine. Ist das Tageslimit erreicht, startet er nicht.

Beides brauchst du nicht von Hand zu schreiben: Auf der Einrichtungsseite steht es unter **Von selbst starten, Daten aus dem Internet**. Du brauchst dafür Firmware 0.9.8 oder neuer.

## Noch zwei Beispiele

```
Name: Tiere raten
Wann: Wenn jemand ein Ratespiel mit Tieren spielen möchte.
---
Du denkst dir ein Tier aus, und der Spieler muss es erraten.
- Der Spieler stellt Ja-Nein-Fragen, du antwortest nur mit Ja, Nein oder Ein bisschen.
- Nach zehn Fragen gibst du einen Tipp.
- Wurde das Tier erraten, zeig mit bild ein Foto davon.
```

```
Name: Omas Rezepte
Wann: Wenn jemand nach einem von Omas Rezepten fragt: Apfelkuchen oder Kartoffelsuppe.
---
Lies das passende Rezept Schritt für Schritt vor und warte nach jedem Schritt, bis man „weiter“ sagt.
Zeig die Zutaten mit zeige_an als Liste.

Apfelkuchen: 200 g Mehl, 100 g Butter, ...
Kartoffelsuppe: 1 kg Kartoffeln, ...
```

## Wenn ein Skill nicht greift

- **Wird nicht erkannt:** Formulier das „Wann“ allgemeiner oder sag beim Fragen den Namen des Skills, zum Beispiel „Lass uns Tiere raten spielen“.
- **Greift zu oft:** Formulier das „Wann“ enger.
- **Fehlt ganz:** Wurde gespeichert? Der Dateiname muss die Regeln oben erfüllen, und unter den Anweisungen muss Text stehen. Gilt erst ab dem nächsten Gespräch.
- **Startet nicht von selbst:** Im Log steht beim Einschalten „Skill <name> startet von selbst“ oder „Zeit nicht verstanden“.
- **Im Log nachsehen:** Beim Gesprächsstart steht dort „skills: N Skills“, beim Laden „Skill <name> geladen“.

## Skills teilen

Eine Skill-Datei ist reiner Text. Zum Einspielen klickst du auf der Einrichtungsseite im Reiter **Skills** auf **Hochladen**. Eine einzelne Datei öffnet sich zum Anpassen, danach klickst du auf **Speichern**. Wählst du mehrere aus, werden sie gleich gespeichert.
