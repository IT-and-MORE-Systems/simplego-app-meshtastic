/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * Fake radio for the tests: several mc_router instances on one simulated medium with a link table,
 * a shared simulated clock and real LoRa airtime per frame. No collisions are modelled; channel
 * activity detection reports busy while a linked neighbour is sending (or when forced). */
#ifndef FAKE_RADIO_H
#define FAKE_RADIO_H

#include "test_util.h"

#define FR_MAX_NODES 8
#define FR_NODE_CAP 32
#define FR_HISTORY_CAP 100
#define FR_TX_LOG 64

struct fr_medium;

typedef struct fr_node {
    struct fr_medium *m;
    int idx;
    mc_router_t router;
    mc_node_t node_store[FR_NODE_CAP];
    mc_history_entry_t hist_store[FR_HISTORY_CAP];
    test_prng_t prng;
    mc_random_ops_t rnd;
    mc_platform_t plat;
    mc_radio_ops_t radio;
    bool transmitting;
    uint32_t tx_end;
    uint8_t frame[MC_MAX_FRAME_LEN];
    size_t len;
    bool force_busy;
    int tx_count;
    /* events seen */
    int ev_rx, ev_delivered, ev_delivered_implicit, ev_failed, ev_node, ev_key_mismatch;
    meshtastic_Data last_rx;
    mc_header_t last_rx_hdr;
    bool last_rx_pki;
    mc_packet_id_t last_event_id;
    meshtastic_Routing_Error last_error;
} fr_node_t;

typedef struct fr_medium {
    fr_node_t *nodes[FR_MAX_NODES];
    int n;
    bool link[FR_MAX_NODES][FR_MAX_NODES];
    float snr[FR_MAX_NODES][FR_MAX_NODES];
    uint32_t now;
    mc_clock_ops_t clock;
    int frames_on_air;
    /* every frame put on air, in order: its decoded header and the index of the sender */
    mc_header_t tx_hdr[FR_TX_LOG];
    int tx_node[FR_TX_LOG];
    int tx_n;
} fr_medium_t;

void fr_medium_init(fr_medium_t *m, uint32_t start_ms);
/* Adds a node with default config (hop limit 3, EU868 LongFast, default channel) and an owner. */
fr_node_t *fr_add_node(fr_medium_t *m, fr_node_t *storage, mc_node_num_t num, uint64_t seed,
                       const mc_router_config_t *cfg_or_null);
void fr_link(fr_medium_t *m, fr_node_t *a, fr_node_t *b, float snr);
void fr_unlink(fr_medium_t *m, fr_node_t *a, fr_node_t *b);
void fr_run(fr_medium_t *m, uint32_t duration_ms);

#endif
