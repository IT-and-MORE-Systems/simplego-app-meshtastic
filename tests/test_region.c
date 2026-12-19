/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 * EU868 / LongFast against the firmware (region row, modemPresetToParams, slot hash, slot time,
 * getCWsize, computeTimeOnAirMsec) and RadioLib's SX126x time on air. */
#include <math.h>

#include "test_util.h"
#include "vectors/reference_vectors.h"

void suite_region(void)
{
    char name[96], exp[96], ours[96];
    const ref_region_t *rg = &REF_REGION[0];
    const mc_region_t *r = &mc_region_eu868;
    snprintf(exp, sizeof(exp), "%.3f-%.3f MHz duty %.1f%% %u dBm", rg->freq_start, rg->freq_end, rg->duty_cycle_percent,
             rg->power_limit_dbm);
    snprintf(ours, sizeof(ours), "%.3f-%.3f MHz duty %.1f%% %d dBm", r->freq_start_hz / 1e6, r->freq_end_hz / 1e6,
             r->duty_cycle_permille / 10.0, r->power_limit_dbm);
    kat("EU868 region", exp, ours);

    mc_modem_t m;
    CHECK_EQ(mc_preset_modem(MC_PRESET_LONG_FAST, &m), MC_OK);
    const ref_preset_t *p = &REF_PRESET[0];
    snprintf(exp, sizeof(exp), "bw %.0f kHz sf %u cr 4/%u preamble %u", p->bw_khz, p->sf, p->cr, p->preamble);
    snprintf(ours, sizeof(ours), "bw %.0f kHz sf %u cr 4/%u preamble %u", m.bw_hz / 1000.0, m.sf, m.cr, m.preamble);
    kat("LongFast modem parameters", exp, ours);
    kat_u("LongFast sync word (firmware RadioLibInterface.h)", 0x2b, m.sync_word);
    CHECK(!m.ldro);
    kat_u("LongFast slot time ms", p->slot_time_ms, mc_slot_time_ms(&m));
    CHECK(strcmp(mc_preset_name(MC_PRESET_LONG_FAST), "LongFast") == 0);

    for (size_t i = 0; i < REF_SLOT_COUNT; i++) {
        const ref_slot_t *s = &REF_SLOT[i];
        snprintf(name, sizeof(name), "djb2('%s')", s->hashed_name);
        kat_u(name, s->djb2, mc_djb2(s->hashed_name));
        uint32_t slot = mc_slot_for(r, m.bw_hz, 0, s->hashed_name, "LongFast");
        uint32_t f = mc_slot_freq_hz(r, m.bw_hz, slot);
        snprintf(exp, sizeof(exp), "slots %u slot %u %.3f MHz", s->num_slots, s->slot, s->freq_mhz);
        snprintf(ours, sizeof(ours), "slots %u slot %u %.3f MHz", mc_slot_count(r, m.bw_hz), slot, f / 1e6);
        snprintf(name, sizeof(name), "EU868 LongFast slot for channel '%s'", s->hashed_name);
        kat(name, exp, ours);
        CHECK(fabs(f / 1e6 - s->freq_mhz) < 0.0005);
    }
    CHECK_EQ(mc_slot_for(r, m.bw_hz, 0, "", "LongFast"), 1);
    CHECK_EQ(mc_slot_freq_hz(r, m.bw_hz, 1), 869525000u);

    for (size_t i = 0; i < REF_AIRTIME_SX126X_COUNT; i++) {
        const ref_airtime_t *a = &REF_AIRTIME_SX126X[i];
        snprintf(name, sizeof(name), "airtime %u bytes (us, RadioLib SX126x)", a->pl);
        kat_u(name, a->us, mc_airtime_us(&m, a->pl));
        snprintf(name, sizeof(name), "airtime %u bytes (ms, as the firmware counts it)", a->pl);
        kat_u(name, a->ms, mc_airtime_ms(&m, a->pl));
    }
    for (size_t i = 0; i < REF_AIRTIME_FW_FORMULA_COUNT; i++) {
        const ref_airtime_fw_t *a = &REF_AIRTIME_FW_FORMULA[i];
        snprintf(name, sizeof(name), "airtime %u bytes (ms, firmware formula)", a->pl);
        kat_u(name, a->ms, mc_airtime_ms(&m, a->pl));
    }

    unsigned cw_bad = 0;
    for (size_t i = 0; i < REF_CW_COUNT; i++) {
        const ref_cw_t *c = &REF_CW[i];
        uint8_t cw = mc_cw_from_snr((float)c->snr);
        uint32_t worst = 2u * MC_CW_MAX * mc_slot_time_ms(&m) + (1u << cw) * mc_slot_time_ms(&m);
        if (cw != c->cw || worst != c->worst_ms) {
            cw_bad++;
            printf("  cw mismatch at snr %.2f: %u/%u vs %u/%u\n", c->snr, c->cw, c->worst_ms, cw, worst);
        }
    }
    snprintf(exp, sizeof(exp), "%u of %u", (unsigned)REF_CW_COUNT, (unsigned)REF_CW_COUNT);
    snprintf(ours, sizeof(ours), "%u of %u", (unsigned)(REF_CW_COUNT - cw_bad), (unsigned)REF_CW_COUNT);
    kat("contention window and worst relay delay by SNR (-25..15 dB)", exp, ours);
    CHECK_EQ(mc_cw_from_util(0), 3);
    CHECK_EQ(mc_cw_from_util(100), 8);
    CHECK_EQ(mc_preset_modem(MC_PRESET_SHORT_TURBO, &m), MC_ERR_ARG); /* 500 kHz does not fit EU868 */
}
