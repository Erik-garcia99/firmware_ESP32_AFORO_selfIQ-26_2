#ifndef BATTERY_LIB_H
#define BATTERY_LIB_H

#include "esp_err.h"

/* F-29: solo el nodo de aforo lleva batería; guía y cámara van a la red.
 * En el ESP32-C3, GPIO 0 es ADC1_CH0 (ADC2 comparte con Wi-Fi). */
#define BATTERY_ADC_GPIO 0
/* Divisor 100k/100k: Vpin = Vbat/2, por lo tanto Vbat = Vpin * 2. */
#define BATTERY_DIVIDER_NUM 2
#define BATTERY_DIVIDER_DEN 1
#define BATTERY_SAMPLE_COUNT 16
#define BATTERY_TASK_STACK_BYTES 4096U
#define BATTERY_TASK_PRIORITY 3U
#define BATTERY_SAMPLE_INTERVAL_MS 60000U
#define BATTERY_LOW_PERCENT 20
/* Nombres de evento del contrato MQTT/Influx ([a-z0-9_]{1,32}). */
#define BATTERY_EVENT_PERCENT "battery_pct"
#define BATTERY_EVENT_MV "voltage_mv"

/* Configura ADC1 + calibración. Idempotente. */
esp_err_t battery_init(void);
/* Promedia muestras y devuelve el voltaje de batería en mV. */
esp_err_t battery_read_mv(int *battery_mv);
/* Porcentaje aproximado de Li-ion según la curva de descarga (0-100). */
int battery_percent(int battery_mv);
/* Tarea: lee y publica batería cada minuto; alerta local si baja de 20 %. */
void battery_task(void *arg);

#endif
