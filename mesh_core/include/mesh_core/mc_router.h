/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * mesh_core: the mesh logic of a stock Meshtastic CLIENT node.
 *
 *   receive:  header -> duplicate cache -> PKI or channel decryption -> node list -> ACK/NAK
 *             -> event to the App -> rebroadcast if hops are left
 *   send:     Data encode -> PKI (direct message, key known) or channel encryption -> transmit
 *             budget (the frame, with all frames already queued, must fit into the hour's duty
 *             cycle share; stricter than stock) -> queue with a random contention delay
 *   relay:    the received ciphertext unchanged, hop_limit - 1, relay_node = us, delay weighted by
 *             SNR (a weak signal relays sooner); cancelled when another node relays first
 *   want_ack: retransmitted (direct message: 5 attempts, broadcast: 3) until an ACK, an implicit
 *             ACK (our packet heard relayed) or a NAK arrives
 * Not in this run: learned next-hop routing (all sends flood, as stock does until a route is
 * learned), XEdDSA signatures and ACK proofs, store and forward, MQTT.
 */
#ifndef MESH_CORE_MC_ROUTER_H
#define MESH_CORE_MC_ROUTER_H

#include "mc_airtime.h"
#include "mc_channel.h"
#include "mc_header.h"
#include "mc_nodes.h"
#include "mc_payload.h"
#include "mc_platform.h"
#include "mc_radio.h"
#include "mc_region.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MC_MAX_CHANNELS 8u
#define MC_TXQ_LEN 16u
#define MC_PENDING_LEN 8u
#define MC_ATTEMPTS_DM 5u        /* NUM_RELIABLE_UNICAST_ATTEMPTS */
#define MC_ATTEMPTS_BROADCAST 3u /* NUM_RELIABLE_RETX */
#define MC_NODEINFO_REPLY_GAP_MS (30u * 60u * 1000u)
#define MC_CHUTIL_LIMIT_PERCENT 40.0f

typedef struct mc_history_entry {
    mc_node_num_t sender;
    mc_packet_id_t id;
    uint32_t rx_ms;
    uint8_t highest_hop_limit;
    bool used;
} mc_history_entry_t;

typedef enum { MC_TX_OWN = 0, MC_TX_ACK, MC_TX_RELAY } mc_tx_kind_t;

typedef struct mc_tx_item {
    bool used;
    mc_tx_kind_t kind;
    uint32_t due_ms;
    float rx_snr; /* relays: SNR of the copy we heard */
    mc_header_t hdr;
    uint16_t len;
    uint8_t frame[MC_MAX_FRAME_LEN];
} mc_tx_item_t;

typedef struct mc_pending {
    bool used;
    mc_node_num_t to;
    mc_packet_id_t id;
    uint8_t retries_left;
    bool quiet; /* an ACK of ours that asked for an ACK itself: retried like any want_ack packet, no event */
    uint32_t next_ms;
    uint16_t len;
    uint8_t frame[MC_MAX_FRAME_LEN];
} mc_pending_t;

typedef enum {
    MC_EVT_RX = 1,        /* a decoded packet for us or a broadcast */
    MC_EVT_DELIVERED,     /* our want_ack packet was acknowledged (implicit for broadcasts) */
    MC_EVT_FAILED,        /* NAK, or no ACK after the last attempt (MAX_RETRANSMIT) */
    MC_EVT_NODE,          /* node list entry added or changed (NodeInfo) */
    MC_EVT_KEY_MISMATCH   /* NodeInfo with a different public key than the one we keep: dropped */
} mc_event_type_t;

typedef struct mc_event {
    mc_event_type_t type;
    mc_header_t hdr;
    const meshtastic_Data *data; /* MC_EVT_RX */
    bool pki;                    /* MC_EVT_RX: arrived as a public-key direct message */
    int channel_index;           /* MC_EVT_RX: -1 for PKI */
    float snr;
    int16_t rssi;
    mc_packet_id_t id;           /* DELIVERED / FAILED: our packet id */
    bool implicit;               /* DELIVERED: heard relayed, not a real ACK */
    meshtastic_Routing_Error error;
} mc_event_t;

typedef void (*mc_event_cb_t)(void *user, const mc_event_t *ev);

typedef struct mc_router_config {
    mc_node_num_t node_num;
    uint8_t hop_limit;         /* 0..7, default 3 */
    bool rebroadcast;          /* false = CLIENT_MUTE: never relays */
    bool ok_to_mqtt;           /* bit 0 of Data.bitfield on own packets; SimpleGo default false */
    const mc_region_t *region; /* default EU868 */
    mc_preset_t preset;        /* default LongFast */
    uint32_t channel_num;      /* 0 = derive the frequency slot from the primary channel's name */
    bool has_owner;
    meshtastic_User owner;     /* our NodeInfo; answered when asked (want_response) */
} mc_router_config_t;

typedef struct mc_router_stats {
    uint32_t rx_good, rx_bad, rx_dupe, rx_undecoded;
    uint32_t tx_own, tx_relay, tx_ack, tx_relay_canceled, tx_busy_retry, tx_refused_budget;
} mc_router_stats_t;

typedef struct mc_router {
    mc_router_config_t cfg;
    mc_platform_t plat;
    mc_radio_ops_t radio;
    mc_event_cb_t cb;
    void *cb_user;

    mc_modem_t modem;
    uint32_t slot_time_ms;
    uint32_t freq_hz;
    uint32_t freq_slot;

    mc_channel_t channels[MC_MAX_CHANNELS];
    uint8_t channel_count;

    bool has_keys;
    uint8_t priv[32];
    uint8_t pub[32];

    mc_nodes_t nodes;
    mc_history_entry_t *history;
    size_t history_cap;

    mc_tx_item_t txq[MC_TXQ_LEN];
    int tx_current; /* index of the frame on air, -1 when idle */
    mc_pending_t pending[MC_PENDING_LEN];
    mc_airtime_t air;

    uint32_t id_counter;
    bool id_counter_init;
    uint32_t last_nodeinfo_ms;
    bool sent_nodeinfo;
    mc_router_stats_t stats;
} mc_router_t;

/* Defaults: hop limit 3, rebroadcast on, EU868, LongFast, no MQTT consent. */
void mc_router_config_default(mc_router_config_t *cfg, mc_node_num_t node_num);

/* Storage for the node list and the duplicate cache comes from the host (stock keeps 100 or more
 * packets in its history). The primary channel starts as the default channel ("" / key 0x01). */
mc_status_t mc_router_init(mc_router_t *r, const mc_router_config_t *cfg, const mc_platform_t *plat,
                           const mc_radio_ops_t *radio, mc_event_cb_t cb, void *cb_user, mc_node_t *node_storage,
                           size_t node_cap, mc_history_entry_t *history_storage, size_t history_cap);

/* Frequency and modem for the radio driver. */
mc_radio_config_t mc_router_radio_config(const mc_router_t *r);

/* Our X25519 key pair (clamped in place). Without keys no direct messages are possible. */
mc_status_t mc_router_set_private_key(mc_router_t *r, const uint8_t priv[32]);

/* Channel 0 is the primary. Replaces index `index` (0..7) or appends with index == count. */
mc_status_t mc_router_set_channel(mc_router_t *r, uint8_t index, const char *name, const uint8_t *psk, size_t psk_len,
                                  bool aead);

/* Send a Data to `to` (MC_BROADCAST for the channel). Direct messages to a node whose public key
 * we know go as PKI direct messages (except NodeInfo, Routing, Position, Traceroute, as stock);
 * a direct text to a node without a known key is refused with MC_ERR_NO_KEY (stock refuses
 * legacy DMs). MC_ERR_DUTY_CYCLE when the transmit budget is used up. */
mc_status_t mc_router_send(mc_router_t *r, mc_node_num_t to, uint8_t channel_index, meshtastic_Data *d, bool want_ack,
                           mc_packet_id_t *id_out);
mc_status_t mc_router_send_text(mc_router_t *r, mc_node_num_t to, uint8_t channel_index, const char *utf8,
                                bool want_ack, mc_packet_id_t *id_out);
mc_status_t mc_router_send_nodeinfo(mc_router_t *r, mc_node_num_t to, uint8_t channel_index, bool want_response);

/* A frame with a good CRC from the radio. */
void mc_router_rx(mc_router_t *r, const uint8_t *frame, size_t len, float snr, int16_t rssi);

/* The frame handed to radio.transmit is done (ok = it went out). */
void mc_router_tx_done(mc_router_t *r, bool ok);

/* Run timers: start the next due transmission, retransmissions. Returns ms until it wants to run
 * again (at most 1000). */
uint32_t mc_router_poll(mc_router_t *r);

/* Transmit budget for the module state page (allowed = the share used is within the limit). */
mc_budget_state_t mc_router_budget(mc_router_t *r);

/* Retransmission timeout for a frame of `frame_len` bytes (stock getRetransmissionMsec). */
uint32_t mc_router_retransmit_ms(mc_router_t *r, uint32_t frame_len);

/* Hop limit for an answer to a packet with this header (stock getHopLimitForResponse). */
uint8_t mc_router_response_hop_limit(const mc_router_t *r, const mc_header_t *req);

/* Wipe keys, channels, node list, history and queues (Deactivated / Erase all). */
void mc_router_wipe(mc_router_t *r);

#ifdef __cplusplus
}
#endif

#endif
