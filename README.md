![Schlaumeier](logo/banner.png)

# Schlaumeier

**A cheeky little voice assistant with an e-paper face, for the Waveshare ESP32-S3-ePaper-1.54 V2.**

*🇩🇪 Deutsche Fassung: [README.de.md](README.de.md)*

Say "Hi ESP" (or "Schlaumeier" in German), ask your question, and Schlaumeier (German for "smart aleck") answers through its speaker. Its
display shows a face while you talk, and then the answer, a picture, a timer or the next tram. There is no server
in between: the device sits in your Wi-Fi and talks directly to the AI provider of your choice. Until it hears the
wake word, no audio leaves the device.

🆕 What's new?  
* **25.12.2026** 1.0: The first finished version. More free memory, and skills like football tell you the actual results.  
* **25.12.2026** 0.9.8: Smart home with Home Assistant, skills that start on their own, updates over Wi-Fi.  
* **24.12.2026** The [manual](#more-guides) is now available in five languages.  
      -- More news? Check the [newsblog](NEWS.md).  

## What it does

| | |
|---|---|
| **Talk** | Wake word on the chip, spoken answers, follow-up questions without the wake word |
| **Shortcuts** | Say just "Shopping list", "Departures", "Weather" or "Status" and it shows it silently, without counting as a question |
| **AI provider** | OpenAI, Google Gemini or Mistral, with your own API key. Or a [custom provider](doku/Eigener-Anbieter.md), even on your computer at home |
| **Web search** | Looks things up when a question needs current information |
| **Home screen** | Clock, date, appointments, shopping and to-do list, questions and cost |
| **Calendar** | Reads up to five iCal addresses (Google, Nextcloud, iCloud, Outlook, waste collection) |
| **Bus and train** | Departures for your home stops and connections from door to door ("How do I get to the zoo?"), via [Transitous](https://transitous.org) |
| **Smart home** | Switches plugs, lights and more through [Home Assistant](doku/Smart-Home.md) in your home network |
| **Pictures** | Photos from Wikipedia, your own pictures, and a picture frame when idle |
| **Everyday helpers** | Timers, reminders, lists (to-do lists per person too), weather, notes ("Remember that ...") |
| **Stories and music** | Plays MP3s from an optional SD card and remembers where you left off |
| **Skills** | Teach it something new with a small text file, no programming. Skills can fetch data from the internet and start on their own at set times. [Ready-made](skills): timetable, football, times tables quiz and bedtime story |
| **Tables** | Shows results in columns, such as the league table or your lessons |
| **Cost control** | Daily question limit and monthly cost on the display |
| **Parental controls** | Child-friendly answers, web search and Wikipedia photos can be blocked, settings locked |

Display, conversation, setup page and [manual](#more-guides) are available in German, English, Spanish, French and Italian.

## What it looks like

| | | |
|---|---|---|
| <img src="doku/bilder/idle.png" alt="Home screen" width="240"> | <img src="doku/bilder/listening.png" alt="Listening" width="240"> | <img src="doku/bilder/thinking.png" alt="Thinking" width="240"> |
| Home screen | Listening | Thinking |
| <img src="doku/bilder/answer.png" alt="Answer" width="240"> | <img src="doku/bilder/weather.png" alt="Weather" width="240"> | <img src="doku/bilder/departures.png" alt="Departures" width="240"> |
| Answer | Weather | Departures |
| <img src="doku/bilder/timer.png" alt="Timer" width="240"> | <img src="doku/bilder/photo.png" alt="Photo" width="240"> | <img src="doku/bilder/usage.png" alt="Usage" width="240"> |
| Timer | Photo | Cost |
| <img src="doku/bilder/player.png" alt="MP3 player" width="240"> | <img src="doku/bilder/route.png" alt="Connection" width="240"> | <img src="doku/bilder/table.png" alt="Table" width="240"> |
| MP3 player | Connection | Table |

## Hardware

- **Waveshare ESP32-S3-ePaper-1.54 V2** (ESP32-S3-PICO-1-N8R8, 8 MB flash, 8 MB PSRAM). The V1 with 4 MB flash
  does not work.
- Optional: a **LiPo battery**. The charge level is shown at the top right.
- Optional: a **microSD card** for [MP3s](#stories-and-music), formatted as FAT32. Everything else works without it.

You also need an **API key** from one of these providers. Setting a spending limit there is a good idea.

| Provider | How it works |
|---|---|
| **OpenAI** (default) | Realtime API, speech to speech. The best tested option. |
| **Google Gemini** | Live API, speech to speech. With a free key, Google may use your data for training. |
| **Mistral** | Speech recognition, chat and speech output one after another, so answers take a little longer. |
| **Custom** | Any server with an OpenAI-compatible interface, on the internet or at home (e.g. Ollama and Speaches), no key needed there. See the [guide](doku/Eigener-Anbieter.md) (in German). |

## Installing

You don't need to install anything, a browser is enough:

1. Download this repository (**Code → Download ZIP**), unpack it and open `tools/schlaumeier.html` in **Chrome**,
   **Edge** or **Firefox** (version 151 or newer) on a computer. The first time, Firefox asks to install an add-on for
   USB access. You need to allow it.
2. Connect the board via USB and click **Install firmware**. The page downloads the ready-made firmware from this
   repository, checks it and writes it to the board.
3. Continue with step 3 of the [setup](#setup).

If the board is not in the list, switch it off, unplug the USB cable, hold the top button and plug the cable back in.

### Updates

Schlaumeier checks once a day whether there is a newer version. If so, it says so once and shows a small arrow at the top left of
the home screen. Tap the top button to open the update, hold it to install. Or just say "Update". This can take a few minutes, and your settings
are kept. If the new version does not start, the old one comes back by itself. Nothing is installed without you.

This needs firmware 0.9.8 or newer. Install the first one via USB: the setup page tells you about new versions as soon as
you connect.

In German it listens for its name, "Schlaumeier", in the other languages for "Hi ESP". You can change that on the setup
page, even to [your own wake word](#your-own-wake-word).

## Building it yourself

You need [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/v5.5.1/esp32s3/get-started/index.html)
**5.5** (tested with 5.5.1):

    git clone https://github.com/NikolaiRadke/Schlaumeier.git
    cd Schlaumeier
    idf.py set-target esp32s3
    idf.py build
    idf.py -p /dev/ttyACM0 flash monitor

The first build downloads all components. If the board does not enter flash mode, hold BOOT, press RESET briefly
and release BOOT.

Your settings live in their own flash partition. `idf.py flash` leaves them alone, only `idf.py erase-flash`
deletes them.

## Setup

1. Connect Schlaumeier via USB and open [`tools/schlaumeier.html`](tools/schlaumeier.html) from the downloaded folder
   in **Chrome**, **Edge** or **Firefox**.
2. Click **Connect** and choose the language at the top.
3. Enter Wi-Fi and API key under **Settings**, and your town under **Place and dates**. Add your home address there
   if you want connections from your door.
4. **Save settings** and restart Schlaumeier.

| | |
|---|---|
| <img src="doku/bilder/setup-settings.png" alt="Settings" width="420"> | <img src="doku/bilder/setup-pictures.png" alt="Pictures" width="420"> |
| Wi-Fi, AI provider, voice, personality | Your own pictures and the picture frame |

Passwords, keys and calendar addresses are never read back from the device. The page occupies the USB port, so
disconnect it before you run `idf.py flash`.

### Parental controls, password and factory reset

All three are on the **Protection** tab.

- **Parental controls** make Schlaumeier answer in a child-friendly way. Web search and Wikipedia photos are blocked
  unless you allow them, and settings can no longer be changed by voice. The blocks are enforced by the firmware. The
  tone of the answers is up to the AI model, which follows the rules most of the time, but not with certainty.
- A **password** locks the setup page. It does not encrypt anything (see [Privacy](#privacy)).
- A **factory reset** deletes all settings and data, but not the firmware. Forgot the password? Hold both buttons for
  10 seconds; the display counts down.

### Skills

Skills teach Schlaumeier something new. Five ready-made ones in five languages are in the folder [`skills`](skills).

1. Open the **Skills** tab of the setup page, click **Upload** and choose a file.
2. A single file opens for editing. For the timetable, enter your subjects; for football, enter your club. Football also needs
   web search.
3. Click **Save**. The skill works from the next conversation on, without a restart.

Say "Skills" to see the list, or "Skill timetable" to start one directly. How to write your own is described in
[Skills.en.md](doku/Skills.en.md).

### Stories and music

With an SD card inside, Schlaumeier plays MP3s. The card is only used for that, settings and notes stay in the flash.

1. Use a microSD card with **FAT32**. Cards up to 32 GB usually come that way, larger ones have to be reformatted.
   Insert it while Schlaumeier is switched off.
2. Open the **MP3** tab of the setup page, choose files or a whole folder and load them onto the card. The tab also
   lists what is on the card and deletes it. For large collections a card reader is faster: create a folder `mp3` on
   the card and copy everything into it.
3. Say "Play the Town Musicians of Bremen", "Continue the story" or "What can you play?".

Each subfolder of `mp3` is one story, its files play in the order of their names. Files directly in `mp3` stand on
their own. While playing, Schlaumeier does **not** listen: press the top button briefly to pause and resume, hold it to
stop. While paused, you can talk to it as usual. Timers and reminders pause the story.

## Operation

| | |
|---|---|
| **Ask something** | "Hi ESP" ("Schlaumeier" in German), or hold the top button |
| **Follow-up** | Just keep talking after the beep, for about 8 seconds |
| **Shortcuts** | Say just "Gallery", "Departures", "Shopping list", "To-do list", "Calendar", "Weather", "Skills" or "Status". It shows it without talking, and it does not count as a question. |
| **Finish** | "Thanks" or "Bye", or say nothing |
| **Top button, short** | Next page: appointments, lists, last displays; also turns the pages of long answers. MP3s: pause and resume |
| **Top button, long** | Stop, also MP3s, switch off an alarm, back to the home screen |
| **Bottom button, 1 second** | Switch off. Press it again to switch on. |
| **Both buttons, 10 seconds** | Factory reset with a countdown. Let go to cancel. |

Try: "What's the weather tomorrow?", "Set a timer for 7 minutes for the eggs", "Put coffee on the list", "Remind me
tomorrow at 9 about the dentist", "Show me a picture of a robin", "When does the next tram leave?", "What did you
cost this month?", "Be quiet until tomorrow".

While Schlaumeier is speaking it does not listen. Use the button to interrupt it.

### More guides

The manual (PDF) is written so that children understand it too, with a page for grown-ups at the end:
[English](doku/Schlaumeier-Manual-EN.pdf) ·
[Deutsch](doku/Schlaumeier-Anleitung.pdf) ·
[Español](doku/Schlaumeier-Manual-ES.pdf) ·
[Français](doku/Schlaumeier-Manuel-FR.pdf) ·
[Italiano](doku/Schlaumeier-Manuale-IT.pdf)

- [Skills](doku/Skills.en.md): teach Schlaumeier something new, with [ready-made skills](skills) in five languages

These guides are in German:

- [AI models](doku/Modelle.md): how Schlaumeier keeps up when a provider replaces a model
- [Custom provider](doku/Eigener-Anbieter.md): other services or models at home, for example with Ollama
- [Provider file](doku/Anbieter.md): what to do when a provider changes its interface
- [Calendar](doku/Kalender.md): where to find the iCal address
- [Smart home](doku/Smart-Home.md): switch plugs and lights, with Home Assistant
- [Pictures](doku/Bilder.md): your own pictures and the picture frame

## What it costs

With OpenAI's `gpt-realtime-2.1-mini`, a typical question (5 seconds of question, 15 seconds of answer) costs
about 0.7 US cents. Ten questions a day come to roughly 2 dollars a month. A web search adds about 1 cent. After 10
questions a day Schlaumeier calls it a day; you can change this limit on the setup page.

The display calculates with the prices in [`modelle.json`](modelle.json). It is an estimate, your provider's bill is
what counts.

## Privacy

- The wake word is recognised on the chip. Audio is only sent after the wake word or a press of the button.
- After that, your voice goes to the AI provider you chose, together with the last exchanges and your notes.
  With a [custom provider](doku/Eigener-Anbieter.md) at home, both stay in your network.
- Once a day it fetches the [model list](modelle.json) and the [provider file](anbieter.json) from GitHub and checks for a
  new version. Nothing about you is sent along.
- The address and token of Home Assistant stay on the device. The AI provider sees your request and the reply.
- Weather and place search use Open-Meteo, timetables Transitous, pictures Wikipedia.
- The home address is optional and stays on the device. When you ask for a connection, its coordinates and your
  destination go to Transitous.
- Wi-Fi password and API keys are stored **unencrypted** in the flash. Whoever has the device can read them.

## To-do lists per person

Enter the names under "Separate lists for" on the **Notes** tab of the setup page, for example "Anna, Ben". Then you can say
"Put tidy the room on Anna's list", "What does Ben still have to do?" or "Anna has tidied her room". Tasks without a name go on
the shared list. The names are sent to your AI provider along with your question.

## Wake word sensitivity

If it often misses the wake word or starts by itself, move the sensitivity slider under **Settings**. Further right it
listens more easily but also starts by itself more often. It applies as soon as you save.

## Your own wake word

Schlaumeier can also listen for a word of your choice. The notebook
[`wakeword/Schlaumeier_WakeWord_Training.ipynb`](wakeword/Schlaumeier_WakeWord_Training.ipynb) (in German) trains a
[microWakeWord](https://github.com/OHF-Voice/micro-wake-word) model in Google Colab. You upload the two resulting files on the setup
page, on the **Wake word and firmware** tab, and set the wake word to your own under **Settings**. This works with the
ready-made firmware. How well it listens depends on the training.

## Where to find things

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
| `main/ui.c`, `main/gfx.c`, `main/epd.c` | Screens, graphics, e-paper driver |
| `main/lang.h` | Languages; texts are written as `T(de, en, es, fr, it)` |
| `main/cal.c`, `main/transit.c`, `main/weather.c`, `main/image.c`, `main/pics.c` | Calendar, departures, weather, pictures |
| `main/mp3.c`, `main/mp3file.c`, `main/card.c` | MP3 player, decoding, SD card |
| `main/models.c`, `main/api.c`, `main/update.c` | Model list, provider file, updates over Wi-Fi |
| `main/console.c`, `main/upload.c` | USB protocol of the setup page, receiving MP3s |
| `tools/` | Setup page, font and logo generators |
| `doku/` | Guides; `doku/quelle/bauen.sh` draws the screens on a PC and builds the manual in all languages from `doku/quelle/texte/` |

## 💙 Support Schlaumeier

Schlaumeier is free and open source. If you like it, a coffee keeps it going:

[![Ko-fi](https://img.shields.io/badge/Ko--fi-Buy%20me%20a%20coffee-FF5E5B?logo=ko-fi&logoColor=white)](https://ko-fi.com/nikolairadke)
[![GitHub Sponsors](https://img.shields.io/badge/GitHub-Sponsor-DB61A2?logo=github&logoColor=white)](https://github.com/sponsors/NikolaiRadke)

## Credits and license

- **Schlaumeier:** Nikolai Radke, [www.monstermaker.de](https://www.monstermaker.de)
- **Wake word "Schlaumeier" and own wake words:** [microWakeWord](https://github.com/OHF-Voice/micro-wake-word) models and
  training (Apache-2.0), run with [TensorFlow Lite Micro](https://github.com/espressif/esp-tflite-micro) (Apache-2.0).
  The voices and recordings behind the built-in model are listed in [`main/wakeword/`](main/wakeword/README.md)
- **Wake words "Hallo ESP" and "Hi ESP":** [ESP-SR](https://github.com/espressif/esp-sr) by Espressif, whose license
  only allows use on Espressif chips
- **Image decoding:** [stb_image](https://github.com/nothings/stb) (public domain)
- **MP3 decoding:** [minimp3](https://github.com/lieff/minimp3) (CC0)
- **Fonts:** display bitmaps from DejaVu Sans (DejaVu fonts license); Nunito on the setup page and in the manual
  ([SIL OFL](doku/quelle/fonts/OFL.txt)); banner lettering drawn from Lilita One (SIL OFL)
- **Data:** [Open-Meteo](https://open-meteo.com) (CC BY 4.0), [Transitous](https://transitous.org),
  [Wikipedia](https://www.wikipedia.org)
- **Sample photos:** cat and coffee cup from [scikit-image](https://scikit-image.org) (CC0)

Schlaumeier is licensed under the **GNU General Public License, version 3 or later** (`GPL-3.0-or-later`), see
[LICENSE](LICENSE). Third-party code keeps its own license.

**Additional permission under section 7 of the GPL, version 3:** If you modify Schlaumeier, or any covered work, by linking
or combining it with ESP-SR or other libraries by Espressif Systems for ESP-IDF (or modified versions of them), the
licensors of Schlaumeier grant you additional permission to convey the resulting work. These libraries keep their own
license terms, for example that ESP-SR may only be used on Espressif chips.
