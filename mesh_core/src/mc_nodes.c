/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo) */
#include "mesh_core/mc_nodes.h"

#include <string.h>

#include "mesh_core/mc_platform.h"

void mc_nodes_init(mc_nodes_t *n, mc_node_t *storage, size_t cap)
{
    n->items = storage;
    n->cap = cap;
    if (storage)
        memset(storage, 0, cap * sizeof(*storage));
}

mc_node_t *mc_nodes_find(mc_nodes_t *n, mc_node_num_t num)
{
    for (size_t i = 0; i < n->cap; i++)
        if (n->items[i].in_use && n->items[i].num == num)
            return &n->items[i];
    return NULL;
}

mc_node_t *mc_nodes_get_or_add(mc_nodes_t *n, mc_node_num_t num, uint32_t now_ms)
{
    mc_node_t *e = mc_nodes_find(n, num);
    if (e)
        return e;
    mc_node_t *slot = NULL;
    uint32_t oldest_age = 0;
    for (size_t i = 0; i < n->cap; i++) {
        mc_node_t *c = &n->items[i];
        if (!c->in_use) {
            slot = c;
            break;
        }
        uint32_t age = now_ms - c->last_heard_ms;
        if (!slot || age > oldest_age) {
            slot = c;
            oldest_age = age;
        }
    }
    if (!slot)
        return NULL;
    mc_wipe(slot, sizeof(*slot));
    slot->in_use = true;
    slot->num = num;
    slot->hops_away = -1;
    slot->last_heard_ms = now_ms;
    return slot;
}

size_t mc_nodes_count(const mc_nodes_t *n)
{
    size_t c = 0;
    for (size_t i = 0; i < n->cap; i++)
        c += n->items[i].in_use;
    return c;
}

void mc_nodes_heard(mc_nodes_t *n, const mc_header_t *h, float snr, int16_t rssi, uint32_t now_ms)
{
    mc_node_t *e = mc_nodes_get_or_add(n, h->from, now_ms);
    if (!e)
        return;
    e->last_heard_ms = now_ms;
    e->snr = snr;
    e->rssi = rssi;
    e->via_mqtt = h->via_mqtt;
    int hops = mc_header_hops_away(h);
    if (hops >= 0)
        e->hops_away = (int8_t)hops;
}

mc_status_t mc_nodes_set_user(mc_nodes_t *n, mc_node_num_t num, const meshtastic_User *u, uint32_t now_ms)
{
    mc_node_t *e = mc_nodes_get_or_add(n, num, now_ms);
    if (!e)
        return MC_ERR_QUEUE_FULL;
    if (e->has_public_key) {
        /* stock: a NodeInfo without the known key, or with another key, is dropped whole */
        if (u->public_key.size != 32 || memcmp(e->public_key, u->public_key.bytes, 32) != 0)
            return MC_ERR_AUTH;
    } else if (u->public_key.size == 32) {
        memcpy(e->public_key, u->public_key.bytes, 32);
        e->has_public_key = true;
    }
    e->has_user = true;
    strncpy(e->user_id, u->id, sizeof(e->user_id) - 1);
    strncpy(e->long_name, u->long_name, sizeof(e->long_name) - 1);
    strncpy(e->short_name, u->short_name, sizeof(e->short_name) - 1);
    e->hw_model = (uint16_t)u->hw_model;
    e->role = (uint8_t)u->role;
    return MC_OK;
}

void mc_nodes_wipe(mc_nodes_t *n)
{
    if (n->items)
        mc_wipe(n->items, n->cap * sizeof(*n->items));
}
