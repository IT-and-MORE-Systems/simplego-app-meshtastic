/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo) */
#include "mesh_core/mc_platform.h"

const char *mc_status_name(mc_status_t s)
{
    switch (s) {
    case MC_OK: return "ok";
    case MC_ERR_ARG: return "bad argument";
    case MC_ERR_SHORT: return "too short";
    case MC_ERR_TOO_LARGE: return "too large";
    case MC_ERR_NO_SENDER: return "no sender";
    case MC_ERR_CRYPTO: return "crypto failed";
    case MC_ERR_AUTH: return "authentication failed";
    case MC_ERR_WEAK_KEY: return "weak key";
    case MC_ERR_NO_KEY: return "no public key";
    case MC_ERR_NO_CHANNEL: return "no channel";
    case MC_ERR_DECODE: return "decode failed";
    case MC_ERR_DUTY_CYCLE: return "transmit budget used up";
    case MC_ERR_QUEUE_FULL: return "queue full";
    case MC_ERR_RADIO: return "radio refused";
    case MC_ERR_DUPLICATE: return "duplicate";
    case MC_ERR_NOT_FOR_US: return "not for us";
    }
    return "unknown";
}

uint32_t mc_random_range(const mc_random_ops_t *rnd, uint32_t lo, uint32_t hi)
{
    if (hi <= lo || !rnd || !rnd->fill)
        return lo;
    uint32_t span = hi - lo;
    uint32_t limit = UINT32_MAX - (UINT32_MAX % span); /* reject the biased tail */
    uint32_t v;
    do {
        uint8_t b[4] = {0};
        if (rnd->fill(rnd->ctx, b, sizeof(b)) != 0)
            return lo;
        v = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
    } while (v >= limit);
    return lo + v % span;
}

void mc_wipe(void *p, size_t n)
{
    volatile uint8_t *v = (volatile uint8_t *)p;
    while (n--)
        *v++ = 0;
}
