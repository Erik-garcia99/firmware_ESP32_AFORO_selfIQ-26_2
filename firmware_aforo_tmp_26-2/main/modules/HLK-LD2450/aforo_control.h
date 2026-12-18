#ifndef SELFIQ_AFORO_CONTROL_H
#define SELFIQ_AFORO_CONTROL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Fixed binary protocol on capacity_atmosphere/command, never control/command.
 * Request: 02 01 | req UUID (16) | boot hex ASCII (16) | deadline BE ms (8) | count.
 * Result: 82 01 | req UUID (16) | status | requested count | current count.
 * Status: 0=committed, 1=expired, 2=busy, 3=conflict, 4=NVS failure. */
#define AFORO_REQUEST_BYTES 43
#define AFORO_RESULT_BYTES 21
#define AFORO_MAX_COUNT 100

typedef struct {
    uint8_t id[16];
    uint64_t deadline_ms;
    uint8_t occupancy;
} aforo_adjustment_t;

static inline bool aforo_parse_adjustment(const uint8_t *data, size_t len,
                                          const char boot[17],
                                          aforo_adjustment_t *out) {
    if (!data || !out || len != AFORO_REQUEST_BYTES ||
        data[0] != 2 || data[1] != 1 || data[42] > AFORO_MAX_COUNT ||
        memcmp(data + 18, boot, 16))
        return false;
    memcpy(out->id, data + 2, 16);
    out->deadline_ms = 0;
    for (int i = 34; i < 42; ++i)
        out->deadline_ms = (out->deadline_ms << 8) | data[i];
    out->occupancy = data[42];
    return true;
}

static inline bool aforo_deadline_valid(uint64_t deadline, uint64_t now) {
    return deadline >= now && deadline - now <= 15000;
}

#endif
