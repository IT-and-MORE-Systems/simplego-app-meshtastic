/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * mesh_core: common types, limits and status codes.
 * Protocol constants follow stock Meshtastic; docs/PROTOCOL.md names the firmware line each one
 * was matched against.
 */
#ifndef MESH_CORE_MC_TYPES_H
#define MESH_CORE_MC_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Over-the-air frame (PROTOCOL.md: header) */
#define MC_HEADER_LEN 16u            /* to, from, id, flags, channel, next_hop, relay_node */
#define MC_MAX_FRAME_LEN 255u        /* SX126x payload limit, header included */
#define MC_MAX_PAYLOAD_LEN (MC_MAX_FRAME_LEN - MC_HEADER_LEN)
#define MC_PKC_OVERHEAD 12u          /* 8 byte CCM tag + 4 byte extra nonce */
#define MC_AEAD_OVERHEAD 12u         /* 12 byte CCM tag on AEAD channels */
#define MC_AEAD_TAG_LEN 12u
#define MC_PKC_TAG_LEN 8u
#define MC_DATA_PAYLOAD_MAX 233u     /* Data.payload limit (Constants.DATA_PAYLOAD_LEN) */

#define MC_BROADCAST 0xFFFFFFFFu
#define MC_HOP_MAX 7u
#define MC_HOP_RELIABLE 3u           /* default hop limit */
#define MC_NO_NEXT_HOP 0u
#define MC_NO_RELAY_NODE 0u

typedef uint32_t mc_node_num_t;
typedef uint32_t mc_packet_id_t;

typedef enum {
    MC_OK = 0,
    MC_ERR_ARG = -1,          /* bad argument */
    MC_ERR_SHORT = -2,        /* frame or buffer too short */
    MC_ERR_TOO_LARGE = -3,    /* would exceed the 255 byte frame */
    MC_ERR_NO_SENDER = -4,    /* header with from == 0 (stock drops these) */
    MC_ERR_CRYPTO = -5,       /* the injected crypto failed */
    MC_ERR_AUTH = -6,         /* CCM tag did not verify */
    MC_ERR_WEAK_KEY = -7,     /* X25519 gave an all-zero secret or the key is unusable */
    MC_ERR_NO_KEY = -8,       /* no public key for the destination */
    MC_ERR_NO_CHANNEL = -9,   /* no channel matches */
    MC_ERR_DECODE = -10,      /* protobuf did not decode, or portnum 0 */
    MC_ERR_DUTY_CYCLE = -11,  /* transmit budget for the hour used up: send refused */
    MC_ERR_QUEUE_FULL = -12,  /* transmit queue or a table is full */
    MC_ERR_RADIO = -13,       /* radio refused the frame */
    MC_ERR_DUPLICATE = -14,   /* frame seen before */
    MC_ERR_NOT_FOR_US = -15
} mc_status_t;

const char *mc_status_name(mc_status_t s);

#ifdef __cplusplus
}
#endif

#endif
