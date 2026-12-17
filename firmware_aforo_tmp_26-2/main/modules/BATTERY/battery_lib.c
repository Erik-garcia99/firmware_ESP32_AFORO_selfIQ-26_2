#include "battery_lib.h"

#include <stdbool.h>
#include <stddef.h>

#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "modules/MQTT/mqtt_lib.h"

static const char *TAG = "BATTERY";

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;
static adc_channel_t s_channel;
static bool s_ready;

/* Curva de descarga Li-ion: voltaje de celda -> porcentaje aproximado. */
static const struct { int mv; int percent; } CURVE[] = {
    {4200, 100}, {4000, 85}, {3800, 60}, {3700, 40}, {3600, 20}, {3400, 5}, {3200, 0},
};

esp_err_t battery_init(void) {
    if (s_ready) return ESP_OK;

    adc_unit_t unit;
    adc_channel_t channel;
    esp_err_t err = adc_oneshot_io_to_channel(BATTERY_ADC_GPIO, &unit, &channel);
    if (err != ESP_OK) return err;
    /* ADC2 se comparte con el Wi-Fi: usar solo ADC1. */
    if (unit != ADC_UNIT_1) return ESP_ERR_INVALID_ARG;

    adc_oneshot_unit_init_cfg_t unit_cfg = {.unit_id = unit};
    err = adc_oneshot_new_unit(&unit_cfg, &s_adc);
    if (err != ESP_OK) return err;

    adc_oneshot_chan_cfg_t chan_cfg = {.atten = ADC_ATTEN_DB_12,
                                       .bitwidth = ADC_BITWIDTH_DEFAULT};
    err = adc_oneshot_config_channel(s_adc, channel, &chan_cfg);
    if (err != ESP_OK) return err;

#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    adc_cali_curve_fitting_config_t cal_cfg = {
        .unit_id = unit, .chan = channel, .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT};
    err = adc_cali_create_scheme_curve_fitting(&cal_cfg, &s_cali);
#elif ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
    adc_cali_line_fitting_config_t cal_cfg = {
        .unit_id = unit, .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT};
    err = adc_cali_create_scheme_line_fitting(&cal_cfg, &s_cali);
#else
    err = ESP_ERR_NOT_SUPPORTED;
#endif
    if (err != ESP_OK) return err;

    s_channel = channel;
    s_ready = true;
    ESP_LOGI(TAG, "[BATTERY] ADC1 canal %d en GPIO %d", (int)channel, BATTERY_ADC_GPIO);
    return ESP_OK;
}

esp_err_t battery_read_mv(int *battery_mv) {
    if (!s_ready || battery_mv == NULL) return ESP_ERR_INVALID_STATE;

    int64_t sum = 0;
    int valid = 0;
    for (int i = 0; i < BATTERY_SAMPLE_COUNT; ++i) {
        int raw = 0, mv = 0;
        if (adc_oneshot_read(s_adc, s_channel, &raw) != ESP_OK) continue;
        if (adc_cali_raw_to_voltage(s_cali, raw, &mv) != ESP_OK) continue;
        sum += mv;
        ++valid;
    }
    if (valid < BATTERY_SAMPLE_COUNT / 2) return ESP_FAIL;
    int pin_mv = (int)(sum / valid);
    *battery_mv = pin_mv * BATTERY_DIVIDER_NUM / BATTERY_DIVIDER_DEN;
    return ESP_OK;
}

int battery_percent(int battery_mv) {
    const int count = (int)(sizeof(CURVE) / sizeof(CURVE[0]));
    if (battery_mv >= CURVE[0].mv) return 100;
    for (int i = 1; i < count; ++i) {
        if (battery_mv >= CURVE[i].mv) {
            int span_mv = CURVE[i - 1].mv - CURVE[i].mv;
            int span_pct = CURVE[i - 1].percent - CURVE[i].percent;
            return CURVE[i].percent + (battery_mv - CURVE[i].mv) * span_pct / span_mv;
        }
    }
    return 0;
}

void battery_task(void *arg) {
    (void)arg;
    esp_err_t err = battery_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "[BATTERY] init falló: %s", esp_err_to_name(err));
        vTaskDelete(NULL);
        return;
    }
    while (1) {
        int mv = 0;
        if (battery_read_mv(&mv) == ESP_OK) {
            int percent = battery_percent(mv);
            ESP_LOGI(TAG, "[BATTERY] %d mV, %d %%", mv, percent);
            esp_err_t pct_err = mqtt_queue_value(BATTERY_EVENT_PERCENT, (double)percent);
            esp_err_t mv_err = mqtt_queue_value(BATTERY_EVENT_MV, (double)mv);
            if (pct_err != ESP_OK || mv_err != ESP_OK) {
                ESP_LOGW(TAG, "[BATTERY] telemetría no aceptada: nivel=%s voltaje=%s",
                         esp_err_to_name(pct_err), esp_err_to_name(mv_err));
            }
            if (percent < BATTERY_LOW_PERCENT) {
                ESP_LOGW(TAG, "[BATTERY] nivel bajo (%d %%): conecte el cargador", percent);
            }
        } else {
            ESP_LOGW(TAG, "[BATTERY] lectura fallida");
        }
        vTaskDelay(pdMS_TO_TICKS(BATTERY_SAMPLE_INTERVAL_MS));
    }
}
