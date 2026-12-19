/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * mesh_core: the node list (who was heard, when, how far, how well, and their public key).
 * The storage array is supplied by the host (PSRAM on the P4). When it is full the node heard
 * longest ago is replaced.
 */
#ifndef MESH_CORE_MC_NODES_H
#define MESH_CORE_MC_NODES_H

#include "mc_header.h"
#include "meshtastic/mesh.pb.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mc_node {
    bool in_use;
    mc_node_num_t num;
    uint32_t last_heard_ms; /* monotonic ms */
    float snr;
    int16_t rssi;
    int8_t hops_away;       /* -1 unknown */
    bool via_mqtt;
    bool has_user;
    char user_id[16];
    char long_name[40];
    char short_name[5];
    uint16_t hw_model;
    uint8_t role;
    bool has_public_key;
    uint8_t public_key[32];
} mc_node_t;

typedef struct mc_nodes {
    mc_node_t *items;
    size_t cap;
} mc_nodes_t;

void mc_nodes_init(mc_nodes_t *n, mc_node_t *storage, size_t cap);
mc_node_t *mc_nodes_find(mc_nodes_t *n, mc_node_num_t num);
mc_node_t *mc_nodes_get_or_add(mc_nodes_t *n, mc_node_num_t num, uint32_t now_ms);
size_t mc_nodes_count(const mc_nodes_t *n);

/* A decoded packet was heard: last heard, signal, hops. */
void mc_nodes_heard(mc_nodes_t *n, const mc_header_t *h, float snr, int16_t rssi, uint32_t now_ms);

/* NodeInfo: names and public key. The first key heard for a node is kept (trust on first use, as
 * stock); a later NodeInfo with another key or without the key is refused whole (MC_ERR_AUTH). */
mc_status_t mc_nodes_set_user(mc_nodes_t *n, mc_node_num_t num, const meshtastic_User *u, uint32_t now_ms);

/* Wipe every entry (Deactivated / Erase all). */
void mc_nodes_wipe(mc_nodes_t *n);

#ifdef __cplusplus
}
#endif

#endif
