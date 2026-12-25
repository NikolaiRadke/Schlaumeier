# KI-Modelle für den Schlaumeier

KI-Anbieter ersetzen ihre Modelle regelmäßig und schalten die alten ab. Damit deshalb niemand neu flashen muss, steht in der Datei [`modelle.json`](../modelle.json), welche Modelle der Schlaumeier benutzt und was sie kosten.

- Jeder Schlaumeier holt sich die Liste nach dem Einschalten und dann einmal am Tag. Ohne Internet nimmt er die zuletzt geladene, sonst die eingebaute.
- Meldet der Anbieter „Modell unbekannt“, lädt er sie sofort neu.
- Wer auf der Einrichtungsseite selbst ein Modell einträgt, behält es. Ein leeres Feld heißt: automatisch.

## Wöchentliche Aktualisierung

Die GitHub-Action [`Modelle`](../.github/workflows/modelle.yml) prüft die Liste jeden Montag gegen die öffentliche [Modell-Liste von LiteLLM](https://github.com/BerriAI/litellm/blob/main/model_prices_and_context_window.json). Sie braucht keine API-Keys.

- Geänderte Preise übernimmt sie.
- 45 Tage vor der Abschaltung eines Modells wechselt sie auf den neuesten Nachfolger derselben Klasse, zum Beispiel von `gpt-realtime-2.1-mini` auf `gpt-realtime-3-mini`. Der darf höchstens doppelt so viel kosten.
- Findet sich bis kurz vor der Abschaltung keiner, nimmt sie den günstigsten Nachfolger, auch wenn er bis zu fünfmal so viel kostet. Sonst würde der Schlaumeier verstummen.
- Ist etwas unklar, lässt sie es, wie es ist, schreibt einen Hinweis in den Bericht und versucht es in der nächsten Woche wieder. Bestätigen muss niemand etwas.
- Mindestens alle 30 Tage erneuert sie das Datum. Ohne Commits würde GitHub die Action nach 60 Tagen abschalten.

Die Action probiert ein neues Modell nicht aus. Ändert ein Anbieter die Schnittstelle selbst, hilft oft die [Anbieter-Datei](Anbieter.md), sonst neue Firmware.

## Von Hand ändern

Eine Zeile in `modelle.json` ändern, `stand` auf das heutige Datum setzen (Listen, die älter sind als die eingebaute, ignoriert der Schlaumeier) und auf `main` bringen. Am nächsten Tag haben es alle Geräte.

| Aufgabe | Wofür |
|---|---|
| `openai_sprache`, `openai_abschrift`, `openai_suche` | Gespräch, Abschrift der Frage und Websuche bei OpenAI |
| `gemini_sprache` | Gespräch bei Google Gemini |
| `mistral_text`, `mistral_abschrift`, `mistral_stimme` | Antworten, Spracherkennung und Sprachausgabe bei Mistral |

Die Preise sind in US-Dollar: `ton_…` und `text_…` je 1 Million Tokens, `je_minute` Ton, `je_suche` und `je_mio_zeichen`.

Braucht ein neues Modell eine neuere Firmware, kommt es mit `"ab_firmware": "1.2"` als **erster** Eintrag in die Liste. Ältere Geräte überspringen es und nehmen den nächsten. Der letzte Eintrag darf kein `ab_firmware` haben.
