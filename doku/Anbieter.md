# Wenn ein Anbieter seine Schnittstelle ändert

OpenAI, Google und Mistral benennen ab und zu Felder um oder verschieben eine Adresse. Damit deshalb niemand neu flashen muss, stehen Adressen und Anpassungen in der Datei [`anbieter.json`](../anbieter.json). Jeder Schlaumeier holt sie wie die [Modell-Liste](Modelle.md) nach dem Einschalten und dann einmal am Tag. Lehnt der Anbieter eine Anfrage ab, lädt er sie sofort neu.

**Eine Änderung auf `main` wirkt auf alle Geräte.** Probier sie deshalb vorher aus.

## Was die Datei kann

Links steht immer der Name, den die Firmware kennt, rechts der heutige beim Anbieter.

| Feld | Wofür |
|---|---|
| `pfad` | Adresse ohne Server. `{modell}` wird durch das Modell ersetzt. |
| `ton` | Nachricht für ein Tonstück, `{ton}` steht für die Daten. Nur bei `openai_sprache` und `gemini_sprache`. |
| `umbenennen` | Felder der Anfrage, mit Punkten für die Ebenen |
| `aendern` | Felder der Anfrage setzen, `null` löscht sie ([JSON Merge Patch](https://www.rfc-editor.org/rfc/rfc7396)) |
| `ereignisse` | Ereignisnamen (`type`), beim Senden und beim Empfangen |
| `antwort` | Feldnamen der Antwort, in jeder Ebene |
| `ab_firmware` | Diesen Eintrag erst ab dieser Version benutzen |
| `hinweis` | Notiz für Menschen |

Zuerst wird umbenannt, dann geändert. Für `mistral_abschrift` zählt nur `pfad` und `antwort`, weil die Aufnahme als Formular verschickt wird.

## Beispiel

OpenAI nennt ein Ereignis anders und verschiebt die Stimme:

```json
"openai_sprache": [
  {
    "hinweis": "Ausgedachtes Beispiel",
    "pfad": "/v2/realtime?model={modell}",
    "ton": {"type": "input_audio_buffer.append", "audio": "{ton}"},
    "umbenennen": {"session.audio.output.voice": "session.voice"},
    "ereignisse": {"response.output_audio.delta": "response.audio.delta"}
  }
]
```

1. Ändern und `stand` auf das heutige Datum setzen. Eine ältere Datei als die eingebaute ignoriert der Schlaumeier.
2. `tests/anbieter.sh` aufrufen. Der Test liest die Datei mit demselben Code wie das Gerät. Auf GitHub läuft er bei jeder Änderung von selbst.
3. Mit einem Gerät ausprobieren, zum Beispiel mit einer selbst gebauten Firmware. Dort ist die Datei eingebaut.
4. Auf `main` bringen.

Je Schnittstelle gilt der erste Eintrag, den die Firmware kann. Braucht eine Änderung neue Firmware, kommt sie mit `ab_firmware` nach **oben**, und der alte Eintrag bleibt darunter stehen.

## Was die Datei nicht kann

- **Server ändern.** Sie stehen fest in der Firmware, damit keine Datei die API-Keys woanders hinschicken kann.
- **Anweisungen und Werkzeuge ändern.** `aendern` darf sie nicht anfassen, sonst ließe sich die Kindersicherung umgehen.
- **Einen neuen Ablauf, ein anderes Tonformat oder eine andere Anmeldung lernen.** Dafür braucht es neue Firmware. Sie kommt als [Update über WLAN](../README.de.md#updates).

Ist ein Feld falsch geschrieben oder unbekannt, verwirft der Schlaumeier die ganze Datei und nimmt die letzte gute.
