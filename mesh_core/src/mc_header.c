/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo) */
#include "mesh_core/mc_header.h"

#include <string.h>

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void mc_header_encode(const mc_header_t *h, uint8_t out[MC_HEADER_LEN])
{
    uint8_t hop_limit = h->hop_limit > MC_HOP_MAX ? MC_HOP_RELIABLE : h->hop_limit;
    uint8_t flags = (uint8_t)(hop_limit & MC_FLAG_HOP_LIMIT_MASK);
    if (h->want_ack)
        flags |= MC_FLAG_WANT_ACK;
    if (h->via_mqtt)
        flags |= MC_FLAG_VIA_MQTT;
    flags |= (uint8_t)((h->hop_start << MC_FLAG_HOP_START_SHIFT) & MC_FLAG_HOP_START_MASK);
    put_le32(out + 0, h->to);
    put_le32(out + 4, h->from);
    put_le32(out + 8, h->id);
    out[12] = flags;
    out[13] = h->channel;
    out[14] = h->next_hop;
    out[15] = h->relay_node;
}

mc_status_t mc_header_decode(const uint8_t *frame, size_t len, mc_header_t *h)
{
    if (!frame || !h)
        return MC_ERR_ARG;
    if (len < MC_HEADER_LEN)
        return MC_ERR_SHORT;
    memset(h, 0, sizeof(*h));
    h->to = get_le32(frame + 0);
    h->from = get_le32(frame + 4);
    h->id = get_le32(frame + 8);
    uint8_t flags = frame[12];
    h->hop_limit = flags & MC_FLAG_HOP_LIMIT_MASK;
    h->hop_start = (uint8_t)((flags & MC_FLAG_HOP_START_MASK) >> MC_FLAG_HOP_START_SHIFT);
    h->want_ack = (flags & MC_FLAG_WANT_ACK) != 0;
    h->via_mqtt = (flags & MC_FLAG_VIA_MQTT) != 0;
    h->channel = frame[13];
    h->next_hop = h->hop_start == 0 ? MC_NO_NEXT_HOP : frame[14];
    h->relay_node = h->hop_start == 0 ? MC_NO_RELAY_NODE : frame[15];
    if (h->from == 0)
        return MC_ERR_NO_SENDER;
    return MC_OK;
}

int mc_header_hops_away(const mc_header_t *h)
{
    if (h->hop_start == 0 || h->hop_start < h->hop_limit)
        return -1;
    return (int)h->hop_start - (int)h->hop_limit;
}

int mc_frame_build(const mc_header_t *h, const uint8_t *payload, size_t payload_len, uint8_t *out, size_t out_cap)
{
    if (!h || !out || (payload_len && !payload))
        return MC_ERR_ARG;
    if (payload_len > MC_MAX_PAYLOAD_LEN)
        return MC_ERR_TOO_LARGE;
    if (out_cap < MC_HEADER_LEN + payload_len)
        return MC_ERR_SHORT;
    mc_header_encode(h, out);
    if (payload_len)
        memmove(out + MC_HEADER_LEN, payload, payload_len);
    return (int)(MC_HEADER_LEN + payload_len);
}
