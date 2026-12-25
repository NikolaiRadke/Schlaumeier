# Kalender für den Schlaumeier

Der Schlaumeier kann bis zu fünf Kalender lesen, zum Beispiel den Familienkalender und die Müllabfuhr. Er zeigt die nächsten Termine auf dem Ruhebildschirm und beantwortet Fragen wie „Was steht morgen an?“ oder „Wann kommt die gelbe Tonne?“. Er liest nur und trägt nie selbst etwas ein.

## Einrichten

1. Schließ den Schlaumeier per USB an und öffne `schlaumeier.html` aus dem [neuesten Release](https://github.com/NikolaiRadke/Schlaumeier/releases/latest) in Chrome, Edge oder Firefox.
2. Klick auf **Verbinden** und dann auf den Reiter **Ort und Termine**.
3. Trag einen **Namen** ein (z. B. „Familie“) und die **iCal-Adresse** (siehe unten).
4. Klick auf **Einstellungen speichern**. Neue Adressen lädt er sofort, danach alle drei Stunden.

Die Adresse ist wie ein Passwort: Wer sie kennt, kann den Kalender lesen. Der Schlaumeier liest sie deshalb nie zurück und schreibt sie nie ins Log. Mit **✕** entfernst du einen Kalender.

## Woher bekomme ich die Adresse?

- **Google Kalender** (am Rechner): Einstellungen → links den Kalender wählen → **Kalender integrieren** → ganz unten **„Privatadresse im iCal-Format“**. Sie endet auf `/private-…/basic.ics`.
  **Nicht** die „Öffentliche Adresse im iCal-Format“ nehmen: Die geht nur, wenn der Kalender öffentlich ist, sonst kommt Fehler 401.
- **Nextcloud:** Kalender → **Teilen** → **Link teilen** → **Abonnement-Link kopieren**. Die Adresse enthält `/public-calendars/` und endet auf `?export`. Der Link „Privaten Link kopieren“ verlangt eine Anmeldung und geht nicht.
- **iCloud:** Kalender → Teilen → **Öffentlicher Kalender**. Die Adresse beginnt mit `webcal://`, das ist in Ordnung.
- **Outlook.com:** Einstellungen → Kalender → Freigegebene Kalender → **Kalender veröffentlichen** → ICS-Link.
- **Müllabfuhr:** Viele Entsorger bieten die Abfuhrtermine als ICS-Adresse an. Gibt es nur eine Datei zum Herunterladen, importier sie in deinen Google- oder Nextcloud-Kalender und trag den ein.

## Was er zeigt und was man fragen kann

Auf dem Ruhebildschirm stehen die nächsten zwei Termine der kommenden sieben Tage, zum Beispiel:

```
14:00 Zahnarzt
Morgen: Gelbe Tonne
```

Gibt es mehr, steht rechts „+ 3 weitere“. Ein kurzer Druck auf die obere Taste zeigt dann alle Termine der sieben Tage.

Fragen, die gehen: „Was steht heute an?“, „Hab ich am Freitag was?“, „Was ist nächste Woche los?“, „Wann kommt die gelbe Tonne?“. Er zeigt die Termine dann als Liste. Er kennt die nächsten 60 Tage, auch wiederkehrende Termine.

## Wenn keine Termine kommen

Schau im Log (Reiter **Log** auf der Einrichtungsseite oder `idf.py monitor`) nach Zeilen mit `kalender:`:

| Meldung | Bedeutung |
|---|---|
| `Kalender 1 (Familie): 36 Termine aus 1381 KB` | Alles gut. |
| `HTTP 401` | Die Adresse verlangt eine Anmeldung. Bei Google: Privatadresse statt öffentlicher Adresse nehmen. |
| `HTTP 404` | Die Adresse gibt es nicht (mehr). Neu kopieren, bei Google ggf. die Privatadresse neu erzeugen. |
| `keine iCal-Datei` | Statt eines Kalenders kam eine Webseite, meist eine Anmeldeseite. |
| `keine Verbindung` | Kein Internet oder der Server antwortet nicht. |
| keine `kalender:`-Zeile | Er hat noch nicht geladen: Das passiert, sobald WLAN und Uhrzeit da sind und kein Gespräch läuft. |

Klappt ein Kalender einmal nicht, behält der Schlaumeier dessen letzte Termine und versucht es nach einer halben Stunde wieder.
