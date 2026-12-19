/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * mesh_core: region, modem preset, frequency slot, airtime and the timing values derived from them.
 * This run carries the EU868 region and the LongFast preset (plus the other EU868 presets'
 * parameters, which are a table).
 */
#ifndef MESH_CORE_MC_REGION_H
#define MESH_CORE_MC_REGION_H

#include "mc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MC_SYNC_WORD 0x2Bu          /* Meshtastic LoRa sync word (SX126x register value 0x24B4) */
#define MC_PREAMBLE_LEN 16u         /* symbols, sub-GHz */
#define MC_CW_MIN 3u
#define MC_CW_MAX 8u
#define MC_PROCESSING_TIME_MS 4500u /* retransmission timeout allowance */
#define MC_CAD_SYMBOLS_SX126X 4u    /* symbols the SX126x scans for channel activity */

typedef enum {
    MC_PRESET_LONG_FAST = 0,
    MC_PRESET_LONG_SLOW = 1,
    MC_PRESET_MEDIUM_SLOW = 3,
    MC_PRESET_MEDIUM_FAST = 4,
    MC_PRESET_SHORT_SLOW = 5,
    MC_PRESET_SHORT_FAST = 6,
    MC_PRESET_LONG_MODERATE = 7,
    MC_PRESET_SHORT_TURBO = 8,
    MC_PRESET_LONG_TURBO = 9
} mc_preset_t; /* values of Config.LoRaConfig.ModemPreset */

typedef struct mc_region {
    const char *name;
    uint32_t freq_start_hz;
    uint32_t freq_end_hz;
    uint32_t spacing_hz;      /* gap between slots */
    uint32_t padding_hz;      /* gap at each side of a slot */
    uint16_t duty_cycle_permille; /* 100 = 10 % */
    int8_t power_limit_dbm;
} mc_region_t;

extern const mc_region_t mc_region_eu868;

typedef struct mc_modem {
    uint32_t bw_hz;
    uint8_t sf;
    uint8_t cr;            /* coding rate denominator 5..8 (4/5 .. 4/8) */
    uint16_t preamble;     /* symbols */
    uint8_t sync_word;
    bool ldro;             /* low data rate optimisation, on when a symbol lasts 16 ms or more */
} mc_modem_t;

/* Display name used as the default channel's name, e.g. "LongFast". NULL for an unknown preset. */
const char *mc_preset_name(mc_preset_t p);

/* Parameters of a preset on a sub-GHz region. MC_ERR_ARG for presets EU868 does not offer. */
mc_status_t mc_preset_modem(mc_preset_t p, mc_modem_t *m);

/* Number of frequency slots for this bandwidth (EU868 at 250 kHz: 1). */
uint32_t mc_slot_count(const mc_region_t *r, uint32_t bw_hz);

/* 1-based slot: channel_num if 1..count, else djb2(name) % count + 1. An empty name hashes as
 * the preset name. */
uint32_t mc_slot_for(const mc_region_t *r, uint32_t bw_hz, uint32_t channel_num, const char *channel_name,
                     const char *preset_name);

/* Centre frequency of a 1-based slot in Hz. */
uint32_t mc_slot_freq_hz(const mc_region_t *r, uint32_t bw_hz, uint32_t slot);

uint32_t mc_djb2(const char *s);

/* Time on air of a LoRa frame of pl bytes (explicit header, CRC on), Semtech SX126x datasheet
 * section 6.1.4, in microseconds; mc_airtime_ms truncates to whole milliseconds as stock does. */
uint32_t mc_airtime_us(const mc_modem_t *m, uint32_t pl);
uint32_t mc_airtime_ms(const mc_modem_t *m, uint32_t pl);

/* Slot time for the contention window: CAD duration + 7.6 ms propagation, turnaround and MAC. */
uint32_t mc_slot_time_ms(const mc_modem_t *m);

/* Contention window size from SNR (dB) or from channel utilisation (percent). */
uint8_t mc_cw_from_snr(float snr);
uint8_t mc_cw_from_util(float util_percent);

#ifdef __cplusplus
}
#endif

#endif
