/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo) */
#include "mesh_core/mc_airtime.h"

#include <string.h>

#define MS_PER_HOUR 3600000u

void mc_airtime_init(mc_airtime_t *a, uint16_t duty_cycle_permille)
{
    memset(a, 0, sizeof(*a));
    a->duty_cycle_permille = duty_cycle_permille;
}

void mc_airtime_sync(mc_airtime_t *a, uint32_t now_sec)
{
    if (!a->started) {
        memset(a->tx_ms, 0, sizeof(a->tx_ms));
        memset(a->chutil_ms, 0, sizeof(a->chutil_ms));
        a->last_sec = now_sec;
        a->started = true;
        return;
    }
    if (now_sec == a->last_sec)
        return;
    uint32_t old = a->last_sec;
    a->last_sec = now_sec;

    uint32_t min_steps = now_sec / 60u - old / 60u;
    if (min_steps >= MC_AIRTIME_MINUTES) {
        memset(a->tx_ms, 0, sizeof(a->tx_ms));
    } else {
        for (uint32_t i = 1; i <= min_steps; i++)
            a->tx_ms[(old / 60u + i) % MC_AIRTIME_MINUTES] = 0;
    }
    uint32_t util_steps = now_sec / 10u - old / 10u;
    if (util_steps > MC_CHUTIL_PERIODS)
        util_steps = MC_CHUTIL_PERIODS;
    for (uint32_t i = 1; i <= util_steps; i++)
        a->chutil_ms[(old / 10u + i) % MC_CHUTIL_PERIODS] = 0;
}

void mc_airtime_log_tx(mc_airtime_t *a, uint32_t now_sec, uint32_t airtime_ms)
{
    mc_airtime_sync(a, now_sec);
    a->tx_ms[(now_sec / 60u) % MC_AIRTIME_MINUTES] += airtime_ms;
    a->chutil_ms[(now_sec / 10u) % MC_CHUTIL_PERIODS] += airtime_ms;
}

void mc_airtime_log_rx(mc_airtime_t *a, uint32_t now_sec, uint32_t airtime_ms)
{
    mc_airtime_sync(a, now_sec);
    a->chutil_ms[(now_sec / 10u) % MC_CHUTIL_PERIODS] += airtime_ms;
}

uint32_t mc_airtime_tx_hour_ms(mc_airtime_t *a, uint32_t now_sec)
{
    mc_airtime_sync(a, now_sec);
    uint32_t sum = 0;
    for (uint32_t i = 0; i < MC_AIRTIME_MINUTES; i++)
        sum += a->tx_ms[i];
    return sum;
}

float mc_airtime_tx_percent(mc_airtime_t *a, uint32_t now_sec)
{
    return ((float)mc_airtime_tx_hour_ms(a, now_sec) / (float)MS_PER_HOUR) * 100.0f;
}

float mc_airtime_channel_util(mc_airtime_t *a, uint32_t now_sec)
{
    mc_airtime_sync(a, now_sec);
    uint32_t sum = 0;
    for (uint32_t i = 0; i < MC_CHUTIL_PERIODS; i++)
        sum += a->chutil_ms[i];
    return ((float)sum / (float)(MC_CHUTIL_PERIODS * 10u * 1000u)) * 100.0f;
}

mc_budget_state_t mc_airtime_budget(mc_airtime_t *a, uint32_t now_sec, bool count)
{
    mc_budget_state_t s = {true, 0, 0, 0};
    s.used_ms = mc_airtime_tx_hour_ms(a, now_sec);
    if (a->duty_cycle_permille == 0 || a->duty_cycle_permille >= 1000) {
        s.limit_ms = MS_PER_HOUR;
        return s;
    }
    s.limit_ms = (uint32_t)((uint64_t)MS_PER_HOUR * a->duty_cycle_permille / 1000u);
    float duty_percent = (float)a->duty_cycle_permille / 10.0f;
    float used_percent = ((float)s.used_ms / (float)MS_PER_HOUR) * 100.0f;
    /* stock: allowed unless the hour's share is above the duty cycle */
    s.allowed = !(used_percent > duty_percent);
    if (!s.allowed) {
        /* Minutes until enough of the oldest minutes have left the window. */
        uint32_t cur = (now_sec / 60u) % MC_AIRTIME_MINUTES;
        uint32_t used = s.used_ms;
        uint8_t m = MC_AIRTIME_MINUTES;
        for (uint32_t k = 1; k <= MC_AIRTIME_MINUTES; k++) {
            used -= a->tx_ms[(cur + k) % MC_AIRTIME_MINUTES];
            if (!(((float)used / (float)MS_PER_HOUR) * 100.0f > duty_percent)) {
                m = (uint8_t)k;
                break;
            }
        }
        s.silent_minutes = m;
        if (count)
            a->refused++;
    }
    return s;
}
