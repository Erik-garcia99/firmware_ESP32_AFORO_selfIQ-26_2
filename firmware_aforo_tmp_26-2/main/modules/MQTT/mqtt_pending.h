#ifndef SELFIQ_MQTT_PENDING_H
#define SELFIQ_MQTT_PENDING_H

#include <stdbool.h>
#include <string.h>

/* Latest-value samples cannot consume the space reserved for discrete events.
 * Snapshots are replaced with a NEW event_id; an old ACK cannot clear them.
 * Crossings remain independent events until ACK (bounded, RAM-only storage). */
#define MQTT_SNAPSHOT_COUNT 7
#define MQTT_CROSSING_CAPACITY 64
#define MQTT_PENDING_COUNT (MQTT_SNAPSHOT_COUNT + MQTT_CROSSING_CAPACITY)

static inline int mqtt_pending_slot(const char *event_type,
                                    const bool occupied[MQTT_PENDING_COUNT]) {
  static const char *const snapshots[MQTT_SNAPSHOT_COUNT] = {
      "occupancy", "entries", "exits", "temperature", "humidity",
      "battery_pct", "voltage_mv"};
  for (int i = 0; i < MQTT_SNAPSHOT_COUNT; ++i)
    if (!strcmp(event_type, snapshots[i]))
      return i;
  for (int i = MQTT_SNAPSHOT_COUNT; i < MQTT_PENDING_COUNT; ++i)
    if (!occupied[i])
      return i;
  return -1;
}

#endif
