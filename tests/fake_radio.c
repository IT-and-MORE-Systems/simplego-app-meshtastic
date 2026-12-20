/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo) */
#include "fake_radio.h"

static uint32_t clock_now(void *ctx)
{
    return ((fr_medium_t *)ctx)->now;
}

static int fr_transmit(void *ctx, const uint8_t *frame, size_t len)
{
    fr_node_t *n = (fr_node_t *)ctx;
    if (n->transmitting || len > MC_MAX_FRAME_LEN)
        return -1;
    memcpy(n->frame, frame, len);
    n->len = len;
    n->transmitting = true;
    n->tx_end = n->m->now + mc_airtime_ms(&n->router.modem, (uint32_t)len);
    n->tx_count++;
    n->m->frames_on_air++;
    if (n->m->tx_n < FR_TX_LOG) {
        (void)mc_header_decode(frame, len, &n->m->tx_hdr[n->m->tx_n]);
        n->m->tx_node[n->m->tx_n++] = n->idx;
    }
    return 0;
}

static bool fr_busy(void *ctx)
{
    fr_node_t *n = (fr_node_t *)ctx;
    if (n->force_busy)
        return true;
    for (int i = 0; i < n->m->n; i++)
        if (i != n->idx && n->m->link[n->idx][i] && n->m->nodes[i]->transmitting)
            return true;
    return false;
}

static void on_event(void *user, const mc_event_t *ev)
{
    fr_node_t *n = (fr_node_t *)user;
    switch (ev->type) {
    case MC_EVT_RX:
        n->ev_rx++;
        n->last_rx = *ev->data;
        n->last_rx_hdr = ev->hdr;
        n->last_rx_pki = ev->pki;
        break;
    case MC_EVT_DELIVERED:
        n->ev_delivered++;
        if (ev->implicit)
            n->ev_delivered_implicit++;
        n->last_event_id = ev->id;
        break;
    case MC_EVT_FAILED:
        n->ev_failed++;
        n->last_event_id = ev->id;
        n->last_error = ev->error;
        break;
    case MC_EVT_NODE:
        n->ev_node++;
        break;
    case MC_EVT_KEY_MISMATCH:
        n->ev_key_mismatch++;
        break;
    }
}

void fr_medium_init(fr_medium_t *m, uint32_t start_ms)
{
    memset(m, 0, sizeof(*m));
    m->now = start_ms;
    m->clock.ctx = m;
    m->clock.now_ms = clock_now;
}

fr_node_t *fr_add_node(fr_medium_t *m, fr_node_t *n, mc_node_num_t num, uint64_t seed, const mc_router_config_t *cfg_in)
{
    memset(n, 0, sizeof(*n));
    n->m = m;
    n->idx = m->n;
    m->nodes[m->n++] = n;
    test_prng_ops(&n->prng, seed, &n->rnd);
    n->plat.crypto = &g_crypto;
    n->plat.random = &n->rnd;
    n->plat.clock = &m->clock;
    n->radio.ctx = n;
    n->radio.transmit = fr_transmit;
    n->radio.channel_busy = fr_busy;
    mc_router_config_t cfg;
    if (cfg_in) {
        cfg = *cfg_in;
        cfg.node_num = num;
    } else {
        mc_router_config_default(&cfg, num);
    }
    cfg.has_owner = true;
    cfg.owner = (meshtastic_User)meshtastic_User_init_zero;
    snprintf(cfg.owner.long_name, sizeof(cfg.owner.long_name), "Test node %08x", (unsigned)num);
    snprintf(cfg.owner.short_name, sizeof(cfg.owner.short_name), "T%02x", (unsigned)(num & 0xff));
    cfg.owner.hw_model = meshtastic_HardwareModel_PRIVATE_HW;
    mc_status_t st = mc_router_init(&n->router, &cfg, &n->plat, &n->radio, on_event, n, n->node_store, FR_NODE_CAP,
                                    n->hist_store, FR_HISTORY_CAP);
    CHECK_EQ(st, MC_OK);
    return n;
}

void fr_link(fr_medium_t *m, fr_node_t *a, fr_node_t *b, float snr)
{
    m->link[a->idx][b->idx] = m->link[b->idx][a->idx] = true;
    m->snr[a->idx][b->idx] = m->snr[b->idx][a->idx] = snr;
}

void fr_unlink(fr_medium_t *m, fr_node_t *a, fr_node_t *b)
{
    m->link[a->idx][b->idx] = m->link[b->idx][a->idx] = false;
}

void fr_run(fr_medium_t *m, uint32_t duration_ms)
{
    const uint32_t end = m->now + duration_ms;
    while ((int32_t)(end - m->now) > 0) {
        m->now += 5;
        for (int i = 0; i < m->n; i++) {
            fr_node_t *s = m->nodes[i];
            if (!s->transmitting || (int32_t)(m->now - s->tx_end) < 0)
                continue;
            s->transmitting = false;
            for (int j = 0; j < m->n; j++)
                if (j != i && m->link[i][j] && !m->nodes[j]->transmitting) /* half duplex */
                    mc_router_rx(&m->nodes[j]->router, s->frame, s->len, m->snr[i][j],
                                 (int16_t)(-120 + (int)m->snr[i][j]));
            mc_router_tx_done(&s->router, true);
        }
        for (int i = 0; i < m->n; i++)
            mc_router_poll(&m->nodes[i]->router);
    }
}
