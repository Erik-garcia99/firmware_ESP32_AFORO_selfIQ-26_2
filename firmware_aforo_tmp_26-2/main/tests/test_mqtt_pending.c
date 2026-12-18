/* Host test:
 * cc -std=c11 -Wall -Wextra -Werror main/tests/test_mqtt_pending.c \
 *   -o /tmp/opencode/test_mqtt_pending && /tmp/opencode/test_mqtt_pending
 */
#include <assert.h>
#include <stdio.h>
#include "../modules/MQTT/mqtt_pending.h"

int main(void) {
  bool occupied[MQTT_PENDING_COUNT] = {false};
  const char *const snapshots[] = {"occupancy", "entries", "exits", "temperature",
                                  "humidity", "battery_pct", "voltage_mv"};
  /* Hundreds of sampling cycles cannot consume crossing slots. */
  for (int cycle = 0; cycle < 1000; ++cycle) {
    for (int i = 0; i < MQTT_SNAPSHOT_COUNT; ++i) {
      int slot = mqtt_pending_slot(snapshots[i], occupied);
      assert(slot == i);
      occupied[slot] = true;
    }
  }
  for (int i = 0; i < MQTT_CROSSING_CAPACITY; ++i) {
    int slot = mqtt_pending_slot(i % 2 ? "entry" : "exit", occupied);
    assert(slot == MQTT_SNAPSHOT_COUNT + i);
    occupied[slot] = true;
  }
  assert(mqtt_pending_slot("entry", occupied) == -1);
  assert(mqtt_pending_slot("exit", occupied) == -1);
  /* Even with 64 unacked crossings, all current totals can be refreshed. */
  for (int i = 0; i < MQTT_SNAPSHOT_COUNT; ++i)
    assert(mqtt_pending_slot(snapshots[i], occupied) == i);
  occupied[MQTT_SNAPSHOT_COUNT + 9] = false;
  assert(mqtt_pending_slot("entry", occupied) == MQTT_SNAPSHOT_COUNT + 9);
  puts("MQTT pending: snapshots bounded; 64 independent crossing slots OK");
  return 0;
}
