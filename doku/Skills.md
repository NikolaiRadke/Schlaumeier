# Skills für den Schlaumeier

Mit Skills bringst du dem Schlaumeier neue Fähigkeiten bei, ohne die Firmware zu ändern. Ein Skill ist eine kleine Textdatei im Speicher des Schlaumeiers. Darin steht, **wann** der Skill passt und **was** der Schlaumeier dann tun soll.

Beispiele: ein Einmaleins-Quiz, eine Gute-Nacht-Geschichte, ein Vokabeltrainer, Familienrezepte oder ein Ratespiel.

Fertige Skills in fünf Sprachen liegen im Ordner [`skills`](../skills).

## So funktioniert es

Der Schlaumeier kennt von jedem Skill nur den **Namen** und das **„Wann“**. Passt eine Bitte dazu, lädt er die Anweisungen des Skills und folgt ihnen, bis das Thema erledigt ist. Deshalb bleibt er auch mit vielen Skills schnell und günstig.

Sagst du nach dem Wake Word nur „Skills“, zeigt er die Liste der installierten Skills. Mit „Skill Einmaleins“ startest du einen direkt, der Name muss nur ungefähr stimmen.

Skills gelten ab dem nächsten Gespräch. Ein Neustart ist nicht nötig.

## Einen Skill anlegen

1. Schließ den Schlaumeier per USB an und öffne `tools/schlaumeier.html` in Chrome oder Edge.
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

In den Anweisungen kannst du die eingebauten Werkzeuge beim Namen nennen:

| Werkzeug | Wofür |
|---|---|
| `zeige_an` | Text, große Zahl, Stichpunkte, Tabelle, Balken oder QR-Code auf dem Display |
| `bild` | Foto aus der Wikipedia anzeigen |
| `timer` | Timer stellen, zum Beispiel für Zähneputzen oder Kochen |
| `erinnere` | Erinnerung zu einer Uhrzeit |
| `liste` | Einkaufs- oder Todo-Liste ändern |
| `merke` / `vergiss` | sich dauerhaft etwas merken oder es vergessen |
| `wetter`, `abfahrten` | Wetter oder Abfahrten von Bus und Bahn |
| `verbindung` | Weg mit Bus und Bahn von Tür zu Tür |
| `suche` | im Internet nachschlagen (wenn die Suche eingeschaltet ist) |

Eine Tabelle verlangst du mit „zeige_an, art tabelle“. Gib am besten ein Muster vor, eine Zeile je Eintrag und die Spalten mit `|` getrennt, zum Beispiel `1|8:00|Mathe`. Ein `>` am Anfang hebt eine Zeile hervor, ein `-` allein ist ein Trennstrich. Es passen höchstens 7 Spalten und 10 Zeilen, viele Spalten brauchen kurze Texte. Der [Stundenplan](../skills/de/stundenplan.txt) zeigt beides. Dafür brauchst du Firmware 0.9.5 oder neuer.

Am zuverlässigsten wird eine Tabelle aus dem Internet mit `#websuche`. Steht das in der ersten Zeile der Anweisungen, führt der Schlaumeier sie selbst als Suchauftrag aus und zeigt das Ergebnis direkt an. Schreib dazu, was gesucht wird, gib ein Muster mit `Titel:` und Zeilen mit `|` vor, und sag, welche Zeile ein `>` bekommt. So arbeitet der Skill [Fußball](../skills/de/fussball.txt).

Beispiel: „Zeig jede Aufgabe mit zeige_an auf dem Display.“ oder „Stell am Ende mit timer einen Timer über zwei Minuten.“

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
- **Im Log nachsehen:** Beim Gesprächsstart steht dort „skills: N Skills“, beim Laden „Skill <name> geladen“.

## Skills teilen

Eine Skill-Datei ist reiner Text. Zum Einspielen klickst du auf der Einrichtungsseite im Reiter **Skills** auf **Hochladen**. Eine einzelne Datei öffnet sich zum Anpassen, danach klickst du auf **Speichern**. Wählst du mehrere aus, werden sie gleich gespeichert.
