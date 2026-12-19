/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * mesh_core: airtime accounting and the transmit budget, as stock Meshtastic keeps them.
 *
 *   transmit budget: own transmit time in 60 one-minute buckets (a rolling hour). A frame is refused
 *     when its own airtime would take the hour's share above the region's duty cycle (EU868: 10 %,
 *     i.e. 360 s per hour). Stricter than stock on purpose: stock checks only the share already used,
 *     so its last frame may end above the line. We are responsible for EU868 compliance, so no frame
 *     may cross it (docs/PROTOCOL.md, deliberate differences).
 *   channel utilisation: every frame heard or sent, in six 10 second buckets (a rolling minute);
 *     it sizes the contention window of our own sends.
 * Time is seconds since start of the monotonic clock, as stock uses uptime seconds.
 */
#ifndef MESH_CORE_MC_AIRTIME_H
#define MESH_CORE_MC_AIRTIME_H

#include "mc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MC_AIRTIME_MINUTES 60u
#define MC_CHUTIL_PERIODS 6u

typedef struct mc_airtime {
    uint32_t tx_ms[MC_AIRTIME_MINUTES];    /* own transmissions per minute of the rolling hour */
    uint32_t chutil_ms[MC_CHUTIL_PERIODS]; /* all airtime per 10 s period */
    uint32_t last_sec;
    bool started;
    uint16_t duty_cycle_permille;          /* 0 or >= 1000: no limit */
    uint32_t refused;                      /* sends refused for the budget */
} mc_airtime_t;

void mc_airtime_init(mc_airtime_t *a, uint16_t duty_cycle_permille);

/* Move the buckets to `now_sec`, clearing the ones that passed. */
void mc_airtime_sync(mc_airtime_t *a, uint32_t now_sec);

void mc_airtime_log_tx(mc_airtime_t *a, uint32_t now_sec, uint32_t airtime_ms);
void mc_airtime_log_rx(mc_airtime_t *a, uint32_t now_sec, uint32_t airtime_ms);

/* Own transmit time in the rolling hour, in ms and in percent. */
uint32_t mc_airtime_tx_hour_ms(mc_airtime_t *a, uint32_t now_sec);
float mc_airtime_tx_percent(mc_airtime_t *a, uint32_t now_sec);

/* Channel utilisation of the rolling minute in percent. */
float mc_airtime_channel_util(mc_airtime_t *a, uint32_t now_sec);

typedef struct mc_budget_state {
    bool allowed;           /* a frame of `frame_ms` fits: used_ms + frame_ms <= limit_ms */
    uint32_t used_ms;       /* own transmit time in the rolling hour */
    uint32_t limit_ms;      /* duty cycle share of an hour (EU868: 360000) */
    uint8_t silent_minutes; /* if refused: minutes until such a frame fits again */
} mc_budget_state_t;

/* The transmit budget check before a frame of `frame_ms` airtime is queued (0 = only report the
 * state). Counts a refusal when `count`. */
mc_budget_state_t mc_airtime_budget(mc_airtime_t *a, uint32_t now_sec, uint32_t frame_ms, bool count);

#ifdef __cplusplus
}
#endif

#endif
