# Where to find things in the code

For everyone who wants to change Schlaumeier. How to build it is in the [README](../README.md#building-it-yourself), other
hardware is covered in [Porting.md](Porting.md). Comments in the code are in German.

| Path | Content |
|---|---|
| `main/main.c` | Start, main loop, buttons |
| `main/realtime.c` | Conversation with OpenAI and Gemini over WebSocket |
| `main/chain.c` | Conversation with Mistral and custom providers: recognition, chat, speech output |
| `main/own.c` | Custom provider: addresses, keys, cleaning up the answer |
| `main/tools.c`, `main/todo.c` | Tools for the model: timer, reminders, lists, quiet mode; to-do lists per person |
| `main/home.c` | Smart home through Home Assistant |
| `main/shortcut.c`, `main/skills.c`, `main/plan.c`, `main/data.c`, `main/table.c` | Shortcuts, skills with start times and data, tables from the web search |
| `main/wake.c`, `main/mww.cc`, `main/wakeword/` | Audio front end, wake words, built-in "Schlaumeier" model |
| `main/board.h` | Pins of the board |
| `main/audio.c`, `main/battery.c`, `main/net.c` | Microphone and speaker, battery, Wi-Fi and clock |
| `main/ui.c`, `main/gfx.c`, `main/epd.c` | Screens, graphics, e-paper driver |
| `main/config.c`, `main/storage.c` | Settings, files in the flash |
| `main/lang.h` | Languages; texts are written as `T(de, en, es, fr, it)` |
| `main/cal.c`, `main/transit.c`, `main/weather.c`, `main/image.c`, `main/pics.c` | Calendar, departures, weather, pictures |
| `main/mp3.c`, `main/mp3file.c`, `main/card.c` | MP3 player, decoding, SD card |
| `main/models.c`, `main/api.c`, `main/update.c` | Model list, provider file, updates over Wi-Fi |
| `main/console.c`, `main/upload.c` | USB protocol of the setup page, receiving MP3s |
| `tools/` | Setup page, font and logo generators |
| `doku/` | Guides; `doku/quelle/bauen.sh` draws the screens on a PC and builds the manual in all languages from `doku/quelle/texte/` |
