/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo) */
#include "mesh_core/mc_region.h"

#include <string.h>

/* EU868 as stock Meshtastic uses it: 869.400 to 869.650 MHz, 10 % duty cycle, 27 dBm ERP limit
 * (ETSI EN 300 220 sub-band 869.40-869.65 MHz). One slot at 250 kHz, centre 869.525 MHz. */
const mc_region_t mc_region_eu868 = {
    .name = "EU_868",
    .freq_start_hz = 869400000u,
    .freq_end_hz = 869650000u,
    .spacing_hz = 0,
    .padding_hz = 0,
    .duty_cycle_permille = 100,
    .power_limit_dbm = 27,
};

const char *mc_preset_name(mc_preset_t p)
{
    switch (p) {
    case MC_PRESET_LONG_FAST: return "LongFast";
    case MC_PRESET_LONG_SLOW: return "LongSlow";
    case MC_PRESET_MEDIUM_SLOW: return "MediumSlow";
    case MC_PRESET_MEDIUM_FAST: return "MediumFast";
    case MC_PRESET_SHORT_SLOW: return "ShortSlow";
    case MC_PRESET_SHORT_FAST: return "ShortFast";
    case MC_PRESET_LONG_MODERATE: return "LongMod";
    case MC_PRESET_SHORT_TURBO: return "ShortTurbo";
    case MC_PRESET_LONG_TURBO: return "LongTurbo";
    }
    return NULL;
}

mc_status_t mc_preset_modem(mc_preset_t p, mc_modem_t *m)
{
    if (!m)
        return MC_ERR_ARG;
    uint32_t bw;
    uint8_t sf, cr;
    switch (p) {
    case MC_PRESET_LONG_FAST: bw = 250000; sf = 11; cr = 5; break;
    case MC_PRESET_LONG_SLOW: bw = 125000; sf = 12; cr = 8; break;
    case MC_PRESET_LONG_MODERATE: bw = 125000; sf = 11; cr = 8; break;
    case MC_PRESET_MEDIUM_SLOW: bw = 250000; sf = 10; cr = 5; break;
    case MC_PRESET_MEDIUM_FAST: bw = 250000; sf = 9; cr = 5; break;
    case MC_PRESET_SHORT_SLOW: bw = 250000; sf = 8; cr = 5; break;
    case MC_PRESET_SHORT_FAST: bw = 250000; sf = 7; cr = 5; break;
    default: return MC_ERR_ARG; /* turbo presets need 500 kHz, wider than EU868's 250 kHz band */
    }
    m->bw_hz = bw;
    m->sf = sf;
    m->cr = cr;
    m->preamble = MC_PREAMBLE_LEN;
    m->sync_word = MC_SYNC_WORD;
    /* symbol time >= 16 ms: 2^sf / bw >= 0.016 s */
    m->ldro = ((uint64_t)1000u << sf) >= (uint64_t)16u * bw;
    return MC_OK;
}

uint32_t mc_slot_count(const mc_region_t *r, uint32_t bw_hz)
{
    uint64_t width = (uint64_t)r->spacing_hz + 2u * r->padding_hz + bw_hz;
    uint64_t span = (uint64_t)r->freq_end_hz - r->freq_start_hz + r->spacing_hz;
    if (!width)
        return 0;
    return (uint32_t)((span + width / 2) / width); /* round to nearest */
}

uint32_t mc_djb2(const char *s)
{
    uint32_t h = 5381;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++)
        h = h * 33u + *p;
    return h;
}

uint32_t mc_slot_for(const mc_region_t *r, uint32_t bw_hz, uint32_t channel_num, const char *channel_name,
                     const char *preset_name)
{
    uint32_t n = mc_slot_count(r, bw_hz);
    if (channel_num > 0 && channel_num <= n)
        return channel_num;
    if (!n)
        return 1;
    const char *name = (channel_name && *channel_name) ? channel_name : preset_name;
    return mc_djb2(name ? name : "") % n + 1;
}

uint32_t mc_slot_freq_hz(const mc_region_t *r, uint32_t bw_hz, uint32_t slot)
{
    uint32_t width = r->spacing_hz + 2u * r->padding_hz + bw_hz;
    return r->freq_start_hz + bw_hz / 2u + r->padding_hz + (slot ? slot - 1u : 0u) * width;
}

static uint32_t symbol_us(const mc_modem_t *m)
{
    return (uint32_t)(((uint64_t)1000000u << m->sf) / m->bw_hz);
}

uint32_t mc_airtime_us(const mc_modem_t *m, uint32_t pl)
{
    /* T = (Npreamble + 4.25) Ts + (8 + ceil((8 PL - 4 SF + 28 + 16 CRC - 20 IH) / (4 (SF - 2 DE))) (CR + 4)) Ts
     * computed in quarter symbols so that it stays in integers; SF5 and SF6 use 6.25 and no +8. */
    uint32_t ts = symbol_us(m);
    uint32_t coeff1_x4 = 17, coeff2 = 8;
    if (m->sf == 5 || m->sf == 6) {
        coeff1_x4 = 25;
        coeff2 = 0;
    }
    uint32_t div = 4u * (uint32_t)(m->ldro ? m->sf - 2 : m->sf);
    int32_t bits = (int32_t)(8 * pl) + 16 - 4 * (int32_t)m->sf + (int32_t)coeff2 + 20;
    if (bits < 0)
        bits = 0;
    uint32_t blocks = ((uint32_t)bits + div - 1) / div;
    uint32_t sym_x4 = ((uint32_t)m->preamble + 8u) * 4u + coeff1_x4 + blocks * m->cr * 4u;
    return (uint32_t)(((uint64_t)ts * sym_x4) / 4u);
}

uint32_t mc_airtime_ms(const mc_modem_t *m, uint32_t pl)
{
    return mc_airtime_us(m, pl) / 1000u;
}

uint32_t mc_slot_time_ms(const mc_modem_t *m)
{
    /* SX126x CAD: (symbols + 0.5) symbol times, at least 2.25; plus 0.2 + 0.4 + 7 ms */
    uint32_t cad_x4 = (MC_CAD_SYMBOLS_SX126X * 4u + 2u);
    if (cad_x4 < 9u)
        cad_x4 = 9u;
    uint64_t us = ((uint64_t)symbol_us(m) * cad_x4) / 4u + 7600u;
    return (uint32_t)(us / 1000u);
}

/* Arduino map(): integer arithmetic on longs, no clamping, the float input truncated toward zero. */
static long arduino_map(long x, long in_min, long in_max, long out_min, long out_max)
{
    return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

uint8_t mc_cw_from_snr(float snr)
{
    return (uint8_t)arduino_map((long)snr, -20, 10, MC_CW_MIN, MC_CW_MAX);
}

uint8_t mc_cw_from_util(float util_percent)
{
    return (uint8_t)arduino_map((long)util_percent, 0, 100, MC_CW_MIN, MC_CW_MAX);
}
