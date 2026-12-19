/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * mesh_core: the 16 byte over-the-air packet header of stock Meshtastic.
 *
 *   offset  size  field
 *   0       4     to          (little endian)
 *   4       4     from        (little endian)
 *   8       4     id          (little endian)
 *   12      1     flags       bits 0-2 hop_limit, bit 3 want_ack, bit 4 via_mqtt, bits 5-7 hop_start
 *   13      1     channel     channel hash; 0 for PKI direct messages
 *   14      1     next_hop    last byte of the next hop's node number, 0 = flood
 *   15      1     relay_node  last byte of the node that sent this copy
 */
#ifndef MESH_CORE_MC_HEADER_H
#define MESH_CORE_MC_HEADER_H

#include "mc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MC_FLAG_HOP_LIMIT_MASK 0x07u
#define MC_FLAG_WANT_ACK 0x08u
#define MC_FLAG_VIA_MQTT 0x10u
#define MC_FLAG_HOP_START_MASK 0xE0u
#define MC_FLAG_HOP_START_SHIFT 5

typedef struct mc_header {
    mc_node_num_t to;
    mc_node_num_t from;
    mc_packet_id_t id;
    uint8_t hop_limit;  /* 0..7 */
    uint8_t hop_start;  /* 0..7; 0 = sender older than firmware 2.3 */
    bool want_ack;
    bool via_mqtt;
    uint8_t channel;
    uint8_t next_hop;
    uint8_t relay_node;
} mc_header_t;

/* Writes 16 bytes. A hop_limit above 7 is sent as 3, as stock does. */
void mc_header_encode(const mc_header_t *h, uint8_t out[MC_HEADER_LEN]);

/* Reads a received frame's header. Errors: MC_ERR_SHORT (len < 16), MC_ERR_NO_SENDER (from == 0).
 * When hop_start is 0 the next_hop and relay_node bytes are not valid and read as 0 (stock). */
mc_status_t mc_header_decode(const uint8_t *frame, size_t len, mc_header_t *h);

/* Hops the packet has taken: hop_start - hop_limit, or -1 when unknown. */
int mc_header_hops_away(const mc_header_t *h);

/* Header plus payload into one frame. Returns the frame length or a negative mc_status_t. */
int mc_frame_build(const mc_header_t *h, const uint8_t *payload, size_t payload_len, uint8_t *out, size_t out_cap);

static inline uint8_t mc_last_byte(mc_node_num_t n) { return (uint8_t)(n & 0xFFu); }

#ifdef __cplusplus
}
#endif

#endif
