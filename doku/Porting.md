# Porting Schlaumeier to other hardware

Schlaumeier has only been built for and tested on the **Waveshare ESP32-S3-ePaper-1.54 V2**. This is a map of what you have
to change for another board, not a tested recipe.

## What the board needs

- **ESP32-S3** with **8 MB PSRAM** and at least **8 MB flash**. Another chip means much more work: the wake word front end
  (ESP-SR) runs only on some Espressif chips, and its license does not allow others.
- A **microphone** and a **speaker**, ideally with an ES8311 codec.
- A **display**. 200 x 200 pixels in black and white fit without changes to the screens.
- **Two buttons** on pins that can wake the chip from deep sleep (GPIO 0 to 21 on the ESP32-S3).
- The chip's **own USB port**. The setup page does not work through a USB-to-serial converter.

The battery, clock chip and SD card are optional.

## What to change

| Part | Where | What to do |
|---|---|---|
| **Pins** | `main/board.h` | Enter the pins of your board. Often this is all a similar board needs. |
| **Display** | `main/epd.c` | Replace the driver, but keep the functions in `epd.h`. It gets a finished picture with 1 bit per pixel (1 = white). |
| **Other display size** | `board.h`, `epd.h`, `gfx.h`, `ui.c` | The most work: many positions in `ui.c` are fixed for 200 x 200. The pictures of the setup page (`tools/schlaumeier.html`) have this size too. |
| **Sound** | `main/audio.c` | For another codec, change `audio_init()`. `audio_read()` must deliver 16 kHz stereo: microphone on the left, speaker signal on the right for echo cancellation. |
| **No speaker signal** | `main/wake.c` | Without the right channel, change the format `"MR"` and switch off echo cancellation (`aec_init`). |
| **Power and buttons** | `main/main.c` | `PIN_VBAT_PWR` keeps the board running on battery. Without such a circuit, remove it. |
| **Battery** | `main/battery.c` | The measuring pin is set here as an ADC channel, not in `board.h`. Without a battery, let `battery_present()` return `false`. |
| **Clock chip** | `main/net.c` | Without a PCF85063 nothing has to change: the time then comes from the internet after each start. |
| **Flash and PSRAM** | `sdkconfig.defaults`, `partitions.csv` | Adjust size and type. There must be room for the firmware twice, for updates over Wi-Fi. |

## Before you share it

**Change the update address.** Otherwise your devices will offer the original firmware as an update, and it does not fit your
board. Set `REPO_BASE` in `main/repo.h` and `FW_BASE` in `tools/schlaumeier.html` to your own repository. It also needs
`modelle.json` and `anbieter.json`. Build the firmware for it with `tools/release.sh`.

Put your own contact address into `USER_AGENT` in `main/transit.c`. The timetable service asks for one.

Schlaumeier is licensed under the GPL, so publish your changes under the same license. See
[Credits and license](../README.md#credits-and-license).

## A good order

1. Get the display running. The start screen appears before Wi-Fi and sound are needed.
2. Connect with the setup page and enter Wi-Fi and API key.
3. Hold the top button and ask something. This tests microphone, speaker and connection.
4. Only then try the wake word.
