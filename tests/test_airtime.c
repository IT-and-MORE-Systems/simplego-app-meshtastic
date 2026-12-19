/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 * Transmit budget (EU868 10 % per rolling hour) and channel utilisation, by the stock rules. */
#include "test_util.h"

void suite_airtime(void)
{
    mc_airtime_t a;
    mc_airtime_init(&a, 100); /* 10 % */
    mc_airtime_sync(&a, 1000);

    /* exactly at the line is still allowed (stock refuses only above it) */
    mc_airtime_log_tx(&a, 1000, 360000);
    mc_budget_state_t s = mc_airtime_budget(&a, 1000, true);
    kat("budget at exactly 360 s of 3600 s", "allowed used=360000 limit=360000",
        s.allowed && s.used_ms == 360000 && s.limit_ms == 360000 ? "allowed used=360000 limit=360000" : "refused");
    mc_airtime_log_tx(&a, 1001, 1);
    s = mc_airtime_budget(&a, 1001, true);
    char ours[96];
    snprintf(ours, sizeof(ours), "%s used=%u silent=%u", s.allowed ? "allowed" : "refused", s.used_ms, s.silent_minutes);
    kat("budget 1 ms above the line", "refused used=360001 silent=60", ours);
    CHECK_EQ(a.refused, 1);

    /* the rolling hour: spread 360 s over the first minutes, the oldest minute leaves first */
    mc_airtime_init(&a, 100);
    uint32_t t0 = 60u * 1000u; /* a minute boundary */
    mc_airtime_sync(&a, t0);
    for (uint32_t i = 0; i < 6; i++)
        mc_airtime_log_tx(&a, t0 + i * 60u, 60001); /* 6 minutes with 60.001 s each = 360.006 s */
    s = mc_airtime_budget(&a, t0 + 6u * 60u, false);
    CHECK(!s.allowed);
    CHECK_EQ(s.silent_minutes, 54); /* the first minute leaves the window 54 minutes later */
    s = mc_airtime_budget(&a, t0 + 59u * 60u, false);
    CHECK(!s.allowed);
    s = mc_airtime_budget(&a, t0 + 60u * 60u, false);
    kat("budget after the oldest minute left the hour", "allowed", s.allowed ? "allowed" : "refused");
    CHECK_EQ(s.used_ms, 5u * 60001u);
    s = mc_airtime_budget(&a, t0 + 3u * 3600u, false);
    CHECK_EQ(s.used_ms, 0);

    /* channel utilisation: six 10 s periods */
    mc_airtime_init(&a, 100);
    mc_airtime_sync(&a, 100);
    mc_airtime_log_rx(&a, 100, 6000);
    mc_airtime_log_tx(&a, 105, 3000);
    float u = mc_airtime_channel_util(&a, 109);
    CHECK(u > 14.99f && u < 15.01f); /* 9 s of 60 s */
    u = mc_airtime_channel_util(&a, 170);
    CHECK(u < 0.01f);

    mc_airtime_init(&a, 0); /* no limit */
    mc_airtime_log_tx(&a, 5, 3600000);
    CHECK(mc_airtime_budget(&a, 5, false).allowed);
}
