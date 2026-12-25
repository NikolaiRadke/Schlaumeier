# Eigener KI-Anbieter

Der Schlaumeier spricht auch mit Servern, die du selbst aussuchst: mit einem Dienst im Internet oder mit einem Rechner bei dir zu Hause. Dann bleibt das Gespräch in deinem Heimnetz, und die Antworten kosten nichts extra.

Er braucht dafür drei Teile, die auch auf verschiedenen Servern laufen dürfen. Jeder muss die Schnittstelle von OpenAI verstehen, das können die meisten.

| Teil | Schnittstelle | Zu Hause zum Beispiel |
|---|---|---|
| Spracherkennung | `/v1/audio/transcriptions` | [Speaches](https://github.com/speaches-ai/speaches) mit Whisper |
| Sprachmodell | `/v1/chat/completions` | [Ollama](https://ollama.com) |
| Sprachausgabe | `/v1/audio/speech`, Antwort als WAV | [Speaches](https://github.com/speaches-ai/speaches) mit Piper |

## Einrichten

Stell auf der Einrichtungsseite unter **Einstellungen** den KI-Anbieter auf **Eigener Anbieter**, füll die Felder aus, speichere und starte den Schlaumeier neu. Oder trag es in `schlaumeier.txt` ein:

    ANBIETER=eigen
    EIGEN_URL=http://192.168.1.20:11434/v1
    EIGEN_MODELL=ministral-3:3b
    EIGEN_STT_URL=http://192.168.1.20:8000/v1
    EIGEN_STT_MODELL=Systran/faster-whisper-small
    EIGEN_TTS_MODELL=speaches-ai/piper-de_DE-thorsten-medium
    EIGEN_STIMME=thorsten

| Schlüssel | Bedeutung |
|---|---|
| `EIGEN_URL`, `EIGEN_KEY`, `EIGEN_MODELL` | Sprachmodell |
| `EIGEN_STT_URL`, `EIGEN_STT_KEY`, `EIGEN_STT_MODELL` | Spracherkennung |
| `EIGEN_TTS_URL`, `EIGEN_TTS_KEY`, `EIGEN_TTS_MODELL`, `EIGEN_STIMME` | Sprachausgabe |
| `EIGEN_PREIS` | Kosten pro Frage in US-Dollar, nur für die Anzeige |

- Fehlt eine Adresse, gilt die vom Teil davor, samt Key. Ein Key geht nie an einen anderen Server als seinen.
- Keys sind freiwillig. Zu Hause braucht es meist keinen.
- `http` geht nur im Heimnetz, sonst muss es `https` sein.
- Nimm zu Hause die IP-Adresse des Rechners und gib sie ihm im Router fest. `localhost` geht nicht, das wäre der Schlaumeier selbst.

## Zu Hause mit Ollama und Speaches

Für Linux. Der Rechner muss laufen, wenn du den Schlaumeier etwas fragst.

**1. Ollama** installieren und ein Modell laden:

    ollama pull ministral-3:3b

Ollama hört sonst nur auf den eigenen Rechner. Mit `sudo systemctl edit ollama` lässt du auch das Heimnetz zu:

    [Service]
    Environment="OLLAMA_HOST=0.0.0.0"
    Environment="OLLAMA_CONTEXT_LENGTH=8192"
    Environment="OLLAMA_KEEP_ALIVE=-1"

Danach `sudo systemctl restart ollama`. Die zweite Zeile gibt dem Modell genug Platz für Anweisungen, Werkzeuge und Verlauf. Die dritte behält es im Arbeitsspeicher, sonst wartest du nach jeder Pause wieder lange. Bei wenig Arbeitsspeicher lass sie weg.

**2. Speaches** starten (mit [Docker](https://docs.docker.com/engine/install/)) und die beiden Modelle laden:

    docker run -d --name speaches --restart unless-stopped -p 8000:8000 \
      -e STT_MODEL_TTL=-1 -e TTS_MODEL_TTL=-1 \
      -v speaches:/home/ubuntu/.cache/huggingface/hub ghcr.io/speaches-ai/speaches:latest-cpu
    curl -X POST http://localhost:8000/v1/models/Systran/faster-whisper-small
    curl -X POST http://localhost:8000/v1/models/speaches-ai/piper-de_DE-thorsten-medium

**3. Prüfen**, am besten von einem anderen Gerät im WLAN: `http://<IP-Adresse>:11434` und `http://<IP-Adresse>:8000/v1/models` müssen antworten. Sonst sperrt vermutlich die Firewall des Rechners.

Beide Dienste haben so kein Passwort. Jeder in deinem WLAN kann sie benutzen, also gib die Ports nie im Router fürs Internet frei.

## Welches Modell?

- Es muss **Werkzeuge** beherrschen („tools“). Damit stellt der Schlaumeier Timer, führt Listen und zeigt etwas an. `codellama`, `tinyllama` und `llama3` können das nicht.
- Es sollte **nicht lange nachdenken**, bevor es antwortet. Der Schlaumeier liest nur die Antwort vor, warten musst du trotzdem.
- Größere Modelle antworten besser. Kleine verrechnen sich schon mal, vergessen ein Werkzeug oder erfinden etwas.

Ohne schnelle Grafikkarte braucht die erste Frage Geduld: Anweisungen und Werkzeuge sind rund 2.800 Tokens lang, und das Modell muss sie einmal ganz lesen. Auf einem Prozessor mit vier Kernen dauert das ungefähr eine Minute. Darum schickt der Schlaumeier sie schon beim Einschalten voraus. Danach liest das Modell nur noch, was neu ist, und eine Antwort kommt meist nach 10 bis 30 Sekunden. Mit der oberen Taste brichst du das Warten ab.

## Was anders ist

- **Websuche:** Dafür nimmt er den Key von OpenAI oder Mistral, wenn einer eingetragen ist. Ohne schlägt er nichts nach.
- **Skills:** Sagst du „Skill“ und einen Namen, öffnet der Schlaumeier die Datei gleich selbst, denn kleine Modelle übersehen das gern.
- **Kindersicherung:** Die Regeln bekommt auch ein eigenes Modell. Kleine Modelle halten sich aber weniger zuverlässig daran, und einen zusätzlichen Filter gibt es nicht. Probier es vorher selbst aus.
- **Kosten:** Der Schlaumeier kennt deine Preise nicht. Trag `EIGEN_PREIS` ein, wenn er mitrechnen soll.
- **Stimme:** Sie lässt sich nur hier ändern, nicht im Gespräch.
- **Modellwechsel:** [`modelle.json`](Modelle.md) und [`anbieter.json`](Anbieter.md) gelten für eigene Anbieter nicht.

## Wenn es nicht klappt

| Meldung | Grund |
|---|---|
| „Keine Antwort von …“ | Rechner aus, falsche Adresse, Firewall, oder Ollama hört nur auf den eigenen Rechner |
| „… kennt das Modell oder die Adresse nicht“ | Name falsch geschrieben oder Modell noch nicht geladen |
| „… lehnt den API-Key ab“ | Key fehlt oder ist falsch |
| „Die Adresse … stimmt nicht“ | Tippfehler, zum Beispiel ein Semikolon statt des Doppelpunkts, oder `http` außerhalb des Heimnetzes |

## Was getestet ist

Der ganze Ablauf mit Ollama (Ministral 3 3B), Whisper small und Piper in einem Simulator des Chips, dazu die Fehlermeldungen oben. Andere Server und Dienste im Internet sind nicht ausprobiert. Klappt einer nicht, schreib gern ein [Issue](https://github.com/NikolaiRadke/Schlaumeier/issues).
