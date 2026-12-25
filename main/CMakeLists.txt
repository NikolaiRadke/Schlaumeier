idf_component_register(
    SRCS "main.c" "epd.c" "gfx.c" "fonts.c" "ui.c" "logo.c" "skills.c" "plan.c" "data.c" "ical.c" "cal.c" "pics.c" "card.c" "mp3.c" "mp3file.c" "upload.c" "storage.c" "config.c" "net.c"
         "audio.c" "wake.c" "realtime.c" "chain.c" "own.c" "home.c" "lang.c" "tools.c" "todo.c" "shortcut.c" "weather.c" "usage.c" "models.c" "repo.c" "api.c" "update.c" "memory.c" "search.c" "table.c" "timetable.c" "battery.c" "image.c" "transit.c" "console.c" "lock.c" "reset.c" "stb_impl.c" "mww.cc"
    INCLUDE_DIRS "."
    EMBED_FILES "wakeword/schlaumeier.tflite"
    EMBED_TXTFILES "wakeword/schlaumeier.json" "../modelle.json" "../anbieter.json"
    PRIV_REQUIRES esp_app_format esp_driver_spi esp_driver_gpio esp_driver_i2c esp_driver_i2s
                  nvs_flash esp_wifi esp_netif esp_event esp_http_client esp-tls
                  mbedtls esp_timer esp_psram json esp_adc esp_partition app_update
                  fatfs sdmmc esp_driver_sdmmc
)

# Der Rest wird auf Groesse uebersetzt, das waere fuers Dekodieren unnoetig langsam
set_source_files_properties(mp3file.c PROPERTIES COMPILE_OPTIONS "-O2;-Wno-error")

# TFLite Micro: gleiche Schalter wie in der Bibliothek, sonst passen die
# Strukturen (TfLiteTensor) nicht zusammen
set_source_files_properties(mww.cc PROPERTIES COMPILE_OPTIONS
    "-DTF_LITE_STATIC_MEMORY;-DTF_LITE_DISABLE_X86_NEON;-Wno-error=unused-function")
