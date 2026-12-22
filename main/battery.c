// Akkuanzeige: Spannung messen, glaetten und in Prozent umrechnen.
// Messung wie im Waveshare-Beispiel: ADC1 Kanal 3, 12 dB, Teiler 1:2.
#include "esp_log.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "battery.h"

static const char *TAG = "akku";
static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;
static bool s_ok = false;
static float s_mv = 0;   // geglaettet

static int read_mv_once(void)
{
    int sum = 0, n = 0;
    for (int i = 0; i < 16; i++) {
        int raw, mv;
        if (adc_oneshot_read(s_adc, ADC_CHANNEL_3, &raw) == ESP_OK &&
            adc_cali_raw_to_voltage(s_cali, raw, &mv) == ESP_OK) {
            sum += mv;
            n++;
        }
    }
    return n ? (sum / n) * 2 : 0;
}

void battery_init(void)
{
    adc_cali_curve_fitting_config_t cc = { .unit_id = ADC_UNIT_1, .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12 };
    adc_oneshot_unit_init_cfg_t uc = { .unit_id = ADC_UNIT_1 };
    adc_oneshot_chan_cfg_t ch = { .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12 };
    if (adc_cali_create_scheme_curve_fitting(&cc, &s_cali) != ESP_OK ||
        adc_oneshot_new_unit(&uc, &s_adc) != ESP_OK ||
        adc_oneshot_config_channel(s_adc, ADC_CHANNEL_3, &ch) != ESP_OK) {
        ESP_LOGW(TAG, "Akkumessung nicht verfuegbar");
        return;
    }
    s_ok = true;
    s_mv = read_mv_once();
    ESP_LOGI(TAG, "Akku: %d mV, %d %%", (int)s_mv, battery_percent());
}

void battery_update(void)
{
    if (!s_ok) return;
    int mv = read_mv_once();
    // Langsam folgen: Lastspitzen (WLAN, Lautsprecher) druecken die Spannung kurz
    s_mv = s_mv * 0.8f + mv * 0.2f;
}

bool battery_present(void) { return s_ok && s_mv > 2500; }
int battery_mv(void) { return (int)s_mv; }

int battery_percent(void)
{
    // Grobe Entladekurve eines LiPo-Akkus
    static const int MV[]  = { 3300, 3500, 3650, 3750, 3850, 4000, 4150 };
    static const int PCT[] = {    0,    8,   20,   40,   60,   85,  100 };
    int mv = (int)s_mv;
    if (mv <= MV[0]) return 0;
    for (int i = 1; i < 7; i++) {
        if (mv <= MV[i]) return PCT[i - 1] + (PCT[i] - PCT[i - 1]) * (mv - MV[i - 1]) / (MV[i] - MV[i - 1]);
    }
    return 100;
}
