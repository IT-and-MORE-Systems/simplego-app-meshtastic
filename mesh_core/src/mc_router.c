/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * Mesh logic of a stock Meshtastic CLIENT node, written from the behaviour documented in
 * docs/PROTOCOL.md (each rule there names the firmware file and line it was matched against). */
#include "mesh_core/mc_router.h"

#include <string.h>

#include "mesh_core/mc_pki.h"

/* ---------------------------------------------------------------- helpers */

static uint32_t now_ms(const mc_router_t *r)
{
    return r->plat.clock->now_ms(r->plat.clock->ctx);
}

static uint32_t now_sec(const mc_router_t *r)
{
    return now_ms(r) / 1000u;
}

static bool reached(uint32_t now, uint32_t t)
{
    return (int32_t)(now - t) >= 0;
}

static uint8_t self_byte(const mc_router_t *r)
{
    return mc_last_byte(r->cfg.node_num);
}

static void emit(mc_router_t *r, const mc_event_t *ev)
{
    if (r->cb)
        r->cb(r->cb_user, ev);
}

static uint32_t pow2_cw(int cw)
{
    if (cw < 0)
        cw = 0;
    if (cw > 15) /* stock leaves out-of-range SNR unclamped; keep the shift defined */
        cw = 15;
    return 1u << cw;
}

static uint32_t own_tx_delay(mc_router_t *r)
{
    uint8_t cw = mc_cw_from_util(mc_airtime_channel_util(&r->air, now_sec(r)));
    return mc_random_range(r->plat.random, 0, pow2_cw(cw)) * r->slot_time_ms;
}

static uint32_t relay_tx_delay(mc_router_t *r, float snr)
{
    /* CLIENT role: after the window reserved for routers (2 * CWmax slots), a random number of
     * slots out of 2^CW, CW growing with SNR: nodes that heard the packet weakly (likely further
     * away) relay first. */
    int cw = (int)(int8_t)mc_cw_from_snr(snr);
    return 2u * MC_CW_MAX * r->slot_time_ms + mc_random_range(r->plat.random, 0, pow2_cw(cw)) * r->slot_time_ms;
}

uint32_t mc_router_retransmit_ms(mc_router_t *r, uint32_t frame_len)
{
    /* stock getRetransmissionMsec(): the encrypted size plus the header is timed with the header
     * added once more (frame_len + 16 bytes) */
    uint32_t airtime = mc_airtime_ms(&r->modem, frame_len + MC_HEADER_LEN);
    uint8_t cw = mc_cw_from_util(mc_airtime_channel_util(&r->air, now_sec(r)));
    uint32_t slots = pow2_cw(cw) + 2u * MC_CW_MAX + pow2_cw((MC_CW_MAX + MC_CW_MIN) / 2);
    return 2u * airtime + slots * r->slot_time_ms + MC_PROCESSING_TIME_MS;
}

uint8_t mc_router_response_hop_limit(const mc_router_t *r, const mc_header_t *req)
{
    int used = mc_header_hops_away(req);
    uint8_t limit = r->cfg.hop_limit;
    if (used >= 0) {
        if (used > (int)limit)
            return (uint8_t)used;
        if (req->hop_start == 0)
            return 0;
        if ((uint8_t)(used + 2) < limit)
            return (uint8_t)(used + 2);
    }
    return limit;
}

static mc_packet_id_t gen_id(mc_router_t *r)
{
    if (!r->id_counter_init) {
        r->id_counter = mc_random_range(r->plat.random, 0, 0x7FFFFFFFu);
        r->id_counter_init = true;
    }
    mc_packet_id_t id;
    do {
        r->id_counter = (r->id_counter + 1u) & 0x3FFu;                     /* low 10 bits: counter */
        id = r->id_counter | (mc_random_range(r->plat.random, 0, 0x7FFFFFFFu) << 10); /* top 22: random */
    } while (id == 0);
    return id;
}

/* ---------------------------------------------------------------- duplicate cache */

static mc_history_entry_t *hist_find(mc_router_t *r, mc_node_num_t sender, mc_packet_id_t id)
{
    for (size_t i = 0; i < r->history_cap; i++)
        if (r->history[i].used && r->history[i].sender == sender && r->history[i].id == id)
            return &r->history[i];
    return NULL;
}

static void hist_insert(mc_router_t *r, mc_node_num_t sender, mc_packet_id_t id, uint8_t hop_limit, uint32_t now)
{
    mc_history_entry_t *slot = NULL;
    uint32_t oldest = 0;
    for (size_t i = 0; i < r->history_cap; i++) {
        mc_history_entry_t *e = &r->history[i];
        if (!e->used) {
            slot = e;
            break;
        }
        if (!slot || now - e->rx_ms > oldest) {
            slot = e;
            oldest = now - e->rx_ms;
        }
    }
    if (!slot)
        return;
    slot->used = true;
    slot->sender = sender;
    slot->id = id;
    slot->rx_ms = now;
    slot->highest_hop_limit = hop_limit;
}

/* Returns true when seen before. Sets *upgraded when this copy has more hops left than any before. */
static bool hist_check(mc_router_t *r, const mc_header_t *h, uint32_t now, bool *upgraded)
{
    *upgraded = false;
    if (h->id == 0)
        return false; /* not a floodable id */
    mc_history_entry_t *e = hist_find(r, h->from, h->id);
    if (e) {
        if (h->hop_limit > e->highest_hop_limit) {
            *upgraded = true;
            e->highest_hop_limit = h->hop_limit;
        }
        e->rx_ms = now;
        return true;
    }
    hist_insert(r, h->from, h->id, h->hop_limit, now);
    return false;
}

/* ---------------------------------------------------------------- transmit queue */

static int txq_find(mc_router_t *r, mc_node_num_t from, mc_packet_id_t id)
{
    for (int i = 0; i < (int)MC_TXQ_LEN; i++)
        if (r->txq[i].used && i != r->tx_current && r->txq[i].hdr.from == from && r->txq[i].hdr.id == id)
            return i;
    return -1;
}

static int txq_add(mc_router_t *r, mc_tx_kind_t kind, const mc_header_t *h, const uint8_t *frame, size_t len,
                   uint32_t due, float snr)
{
    for (int i = 0; i < (int)MC_TXQ_LEN; i++) {
        mc_tx_item_t *t = &r->txq[i];
        if (t->used)
            continue;
        t->used = true;
        t->kind = kind;
        t->due_ms = due;
        t->rx_snr = snr;
        t->hdr = *h;
        t->len = (uint16_t)len;
        memcpy(t->frame, frame, len);
        return i;
    }
    return -1;
}

/* Airtime of every frame queued or on air and not yet booked: reserved against the transmit budget,
 * so that frames queued together cannot cross the hour's limit between them. */
static uint32_t queued_airtime_ms(mc_router_t *r)
{
    uint32_t sum = 0;
    for (size_t i = 0; i < MC_TXQ_LEN; i++)
        if (r->txq[i].used)
            sum += mc_airtime_ms(&r->modem, r->txq[i].len);
    return sum;
}

/* Budget check for one more frame of `len` bytes. */
static bool budget_allows(mc_router_t *r, uint32_t now_s, size_t len)
{
    uint32_t need = mc_airtime_ms(&r->modem, (uint32_t)len) + queued_airtime_ms(r);
    if (mc_airtime_budget(&r->air, now_s, need, true).allowed)
        return true;
    r->stats.tx_refused_budget++;
    return false;
}

static void txq_remove(mc_router_t *r, int idx)
{
    mc_wipe(&r->txq[idx], sizeof(r->txq[idx]));
}

/* ---------------------------------------------------------------- pending (want_ack) */

static mc_pending_t *pending_find(mc_router_t *r, mc_packet_id_t id)
{
    for (size_t i = 0; i < MC_PENDING_LEN; i++)
        if (r->pending[i].used && r->pending[i].id == id)
            return &r->pending[i];
    return NULL;
}

static void pending_extend(mc_router_t *r, mc_packet_id_t except, uint32_t ms)
{
    for (size_t i = 0; i < MC_PENDING_LEN; i++)
        if (r->pending[i].used && r->pending[i].id != except)
            r->pending[i].next_ms += ms;
}

/* ---------------------------------------------------------------- building our own packets */

static bool port_allows_pkc(uint32_t portnum, bool have_key)
{
    switch (portnum) {
    case meshtastic_PortNum_TRACEROUTE_APP:
    case meshtastic_PortNum_NODEINFO_APP:
    case meshtastic_PortNum_ROUTING_APP:
    case meshtastic_PortNum_POSITION_APP:
        return false;
    case meshtastic_PortNum_KEY_VERIFICATION_APP:
        return have_key;
    default:
        return true;
    }
}

typedef struct send_args {
    mc_node_num_t to;
    uint8_t channel_index;
    meshtastic_Data *d;
    bool want_ack;
    uint8_t hop_limit;
    mc_tx_kind_t kind;
} send_args_t;

static mc_status_t send_internal(mc_router_t *r, const send_args_t *a, mc_packet_id_t *id_out)
{
    if (!a->d || a->channel_index >= r->channel_count || a->to == r->cfg.node_num || a->to == 0)
        return MC_ERR_ARG;
    const uint32_t now = now_ms(r);

    const bool bcast = a->to == MC_BROADCAST;
    mc_data_mark_outgoing(a->d, r->cfg.ok_to_mqtt);
    uint8_t plain[MC_MAX_FRAME_LEN];
    size_t plain_len = 0;
    mc_status_t st = mc_data_encode(a->d, plain, sizeof(plain), &plain_len);
    if (st != MC_OK)
        return st;

    mc_header_t h;
    memset(&h, 0, sizeof(h));
    h.to = a->to;
    h.from = r->cfg.node_num;
    h.id = gen_id(r);
    h.hop_limit = a->hop_limit > MC_HOP_MAX ? MC_HOP_RELIABLE : a->hop_limit;
    h.hop_start = h.hop_limit;
    h.want_ack = a->want_ack && !bcast; /* never on broadcasts over the air */
    h.relay_node = self_byte(r);
    h.next_hop = MC_NO_NEXT_HOP;

    const mc_node_t *dest = bcast ? NULL : mc_nodes_find(&r->nodes, a->to);
    const bool have_key = dest && dest->has_public_key;
    const bool use_pki = !bcast && r->has_keys && port_allows_pkc(a->d->portnum, have_key);

    uint8_t frame[MC_MAX_FRAME_LEN];
    size_t enc_len = 0;
    if (use_pki) {
        if (!have_key)
            return MC_ERR_NO_KEY; /* stock refuses a legacy (channel-encrypted) DM */
        if (plain_len + MC_HEADER_LEN + MC_PKC_OVERHEAD > MC_MAX_FRAME_LEN)
            return MC_ERR_TOO_LARGE;
        st = mc_pki_encrypt(r->plat.crypto, r->plat.random, r->priv, dest->public_key, h.from, h.id, plain, plain_len,
                            frame + MC_HEADER_LEN, sizeof(frame) - MC_HEADER_LEN, &enc_len);
        h.channel = 0;
    } else {
        const mc_channel_t *ch = &r->channels[a->channel_index];
        size_t extra = ch->aead ? MC_AEAD_OVERHEAD : 0;
        if (plain_len + MC_HEADER_LEN + extra > MC_MAX_FRAME_LEN)
            return MC_ERR_TOO_LARGE;
        st = mc_channel_encrypt(r->plat.crypto, ch, h.from, h.to, h.id, plain, plain_len, frame + MC_HEADER_LEN,
                                sizeof(frame) - MC_HEADER_LEN, &enc_len);
        h.channel = ch->hash;
    }
    mc_wipe(plain, sizeof(plain));
    if (st != MC_OK)
        return st;
    int flen = mc_frame_build(&h, frame + MC_HEADER_LEN, enc_len, frame, sizeof(frame));
    if (flen < 0)
        return (mc_status_t)flen;

    /* transmit budget: this frame's airtime must fit into the hour's duty cycle share */
    if (!budget_allows(r, now / 1000u, (size_t)flen)) {
        mc_wipe(frame, sizeof(frame));
        return MC_ERR_DUTY_CYCLE;
    }

    mc_pending_t *p = NULL;
    if (a->want_ack) {
        for (size_t i = 0; i < MC_PENDING_LEN && !p; i++)
            if (!r->pending[i].used)
                p = &r->pending[i];
        /* an ACK is sent even when no slot is left to retry it */
        if (!p && a->kind != MC_TX_ACK)
            return MC_ERR_QUEUE_FULL;
    }
    int q = txq_add(r, a->kind, &h, frame, (size_t)flen, now + own_tx_delay(r), 0.0f);
    if (q < 0)
        return MC_ERR_QUEUE_FULL;

    hist_insert(r, h.from, h.id, h.hop_limit, now); /* ignore our own packet when it comes back */
    pending_extend(r, h.id, mc_airtime_ms(&r->modem, (uint32_t)flen));
    if (p) {
        memset(p, 0, sizeof(*p));
        p->used = true;
        p->to = h.to;
        p->id = h.id;
        p->quiet = a->kind == MC_TX_ACK;
        p->retries_left = (uint8_t)((bcast ? MC_ATTEMPTS_BROADCAST : MC_ATTEMPTS_DM) - 1u);
        p->len = (uint16_t)flen;
        memcpy(p->frame, frame, (size_t)flen);
        p->next_ms = now + mc_router_retransmit_ms(r, (uint32_t)flen);
    }
    if (id_out)
        *id_out = h.id;
    return MC_OK;
}

static void send_ack_nak(mc_router_t *r, meshtastic_Routing_Error err, mc_node_num_t to, mc_packet_id_t request_id,
                         int channel_index, uint8_t hop_limit, bool ack_wants_ack)
{
    meshtastic_Data d;
    if (mc_data_routing(&d, err, request_id) != MC_OK)
        return;
    send_args_t a = {to, (uint8_t)(channel_index < 0 ? 0 : channel_index), &d, ack_wants_ack, hop_limit, MC_TX_ACK};
    (void)send_internal(r, &a, NULL);
}

/* ---------------------------------------------------------------- receiving */

static mc_status_t try_decode(mc_router_t *r, const mc_header_t *h, const uint8_t *payload, size_t plen,
                              meshtastic_Data *d, bool *pki, int *chidx)
{
    uint8_t plain[MC_MAX_FRAME_LEN];
    size_t n = 0;
    *pki = false;
    *chidx = -1;
    if (h->channel == 0 && h->to == r->cfg.node_num && plen > MC_PKC_OVERHEAD && r->has_keys) {
        const mc_node_t *src = mc_nodes_find(&r->nodes, h->from);
        if (src && src->has_public_key &&
            mc_pki_decrypt(r->plat.crypto, r->priv, src->public_key, h->from, h->id, payload, plen, plain,
                           sizeof(plain), &n) == MC_OK) {
            mc_status_t st = mc_data_decode(plain, n, d); /* authenticated: no other key can fit */
            mc_wipe(plain, sizeof(plain));
            if (st == MC_OK)
                *pki = true;
            return st;
        }
    }
    for (uint8_t i = 0; i < r->channel_count; i++) {
        const mc_channel_t *ch = &r->channels[i];
        if (ch->key_len < 0 || ch->hash != h->channel)
            continue;
        if (mc_channel_decrypt(r->plat.crypto, ch, h->from, h->to, h->id, payload, plen, plain, sizeof(plain), &n) !=
            MC_OK)
            continue; /* AEAD tag failed: no CTR fallback */
        mc_status_t st = mc_data_decode(plain, n, d);
        mc_wipe(plain, sizeof(plain));
        if (st != MC_OK)
            continue;
        if (h->to == r->cfg.node_num && d->portnum == meshtastic_PortNum_TEXT_MESSAGE_APP)
            return MC_ERR_DECODE; /* stock rejects a text DM that is not PKI encrypted ("legacy DM") */
        *chidx = i;
        return MC_OK;
    }
    mc_wipe(plain, sizeof(plain));
    return MC_ERR_NO_CHANNEL;
}

static void perhaps_rebroadcast(mc_router_t *r, const mc_header_t *h, const uint8_t *frame, size_t len, float snr)
{
    if (!r->cfg.rebroadcast || h->to == r->cfg.node_num || h->from == r->cfg.node_num || h->hop_limit == 0 ||
        h->id == 0 || h->to == 0)
        return;
    if (h->next_hop != MC_NO_NEXT_HOP && h->next_hop != self_byte(r))
        return; /* directed to another relay */
    if (txq_find(r, h->from, h->id) >= 0)
        return;
    if (!budget_allows(r, now_sec(r), len))
        return;
    mc_header_t c = *h;
    c.hop_limit = (uint8_t)(h->hop_limit - 1u);
    c.relay_node = self_byte(r);
    c.next_hop = MC_NO_NEXT_HOP; /* no learned route: flood on */
    if (c.to == MC_BROADCAST)
        c.want_ack = false;
    uint8_t out[MC_MAX_FRAME_LEN];
    int n = mc_frame_build(&c, frame + MC_HEADER_LEN, len - MC_HEADER_LEN, out, sizeof(out));
    if (n < 0)
        return;
    (void)txq_add(r, MC_TX_RELAY, &c, out, (size_t)n, now_ms(r) + relay_tx_delay(r, snr), snr);
}

static void cancel_relay(mc_router_t *r, mc_node_num_t from, mc_packet_id_t id)
{
    int q = txq_find(r, from, id);
    if (q >= 0 && r->txq[q].kind == MC_TX_RELAY) {
        txq_remove(r, q);
        r->stats.tx_relay_canceled++;
    }
}

static void maybe_reply_nodeinfo(mc_router_t *r, const mc_header_t *h, int chidx, uint32_t now)
{
    if (!r->cfg.has_owner || h->from == r->cfg.node_num)
        return;
    if (mc_airtime_channel_util(&r->air, now / 1000u) >= MC_CHUTIL_LIMIT_PERCENT)
        return;
    if (r->sent_nodeinfo && now - r->last_nodeinfo_ms < MC_NODEINFO_REPLY_GAP_MS)
        return;
    meshtastic_User u = r->cfg.owner;
    mc_user_id_for(r->cfg.node_num, u.id);
    if (r->has_keys) {
        u.public_key.size = 32;
        memcpy(u.public_key.bytes, r->pub, 32);
    }
    meshtastic_Data d;
    if (mc_data_nodeinfo(&d, &u, false) != MC_OK)
        return;
    d.request_id = h->id;
    send_args_t a = {h->from, (uint8_t)(chidx < 0 ? 0 : chidx), &d, false, mc_router_response_hop_limit(r, h), MC_TX_OWN};
    if (send_internal(r, &a, NULL) == MC_OK) {
        r->last_nodeinfo_ms = now;
        r->sent_nodeinfo = true;
    }
}

static void handle_decoded(mc_router_t *r, const mc_header_t *h, meshtastic_Data *d, bool pki, int chidx, float snr,
                           int16_t rssi, uint32_t now)
{
    const bool to_us = h->to == r->cfg.node_num;
    const bool bcast = h->to == MC_BROADCAST;
    mc_nodes_heard(&r->nodes, h, snr, rssi, now);

    /* ACK or NAK for one of ours */
    bool consumed = false;
    if (to_us && d->portnum == meshtastic_PortNum_ROUTING_APP && d->request_id) {
        meshtastic_Routing rt;
        meshtastic_Routing_Error err = meshtastic_Routing_Error_NONE;
        if (mc_data_get_routing(d, &rt) == MC_OK && rt.which_variant == meshtastic_Routing_error_reason_tag)
            err = rt.error_reason;
        mc_pending_t *p = pending_find(r, d->request_id);
        if (p && p->quiet) {
            mc_wipe(p, sizeof(*p)); /* the ACK of our ACK: stops its retries, nothing to report */
        } else if (p) {
            mc_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = err == meshtastic_Routing_Error_NONE ? MC_EVT_DELIVERED : MC_EVT_FAILED;
            ev.hdr = *h;
            ev.id = p->id;
            ev.error = err;
            ev.snr = snr;
            ev.rssi = rssi;
            mc_wipe(p, sizeof(*p));
            emit(r, &ev);
        }
        consumed = true;
    }

    /* an ACK or reply to someone else's direct message: stop relaying the original */
    if ((d->request_id || d->reply_id) && !to_us && !bcast)
        cancel_relay(r, h->to, d->request_id);

    /* answer want_ack */
    if (to_us && h->want_ack) {
        if (d->portnum == meshtastic_PortNum_TEXT_MESSAGE_APP ||
            d->portnum == meshtastic_PortNum_TEXT_MESSAGE_COMPRESSED_APP)
            /* a text DM that asked for an ACK gets an ACK that asks for one itself, replies included */
            send_ack_nak(r, meshtastic_Routing_Error_NONE, h->from, h->id, pki ? 0 : chidx,
                         mc_router_response_hop_limit(r, h), true);
        else if (!d->request_id && !d->reply_id)
            send_ack_nak(r, meshtastic_Routing_Error_NONE, h->from, h->id, pki ? 0 : chidx,
                         mc_router_response_hop_limit(r, h), false);
        else if (mc_header_hops_away(h) == 0 || h->next_hop != MC_NO_NEXT_HOP)
            send_ack_nak(r, meshtastic_Routing_Error_NONE, h->from, h->id, pki ? 0 : chidx, 0, false);
    }

    if (d->portnum == meshtastic_PortNum_NODEINFO_APP) {
        meshtastic_User u;
        if (mc_data_get_user(d, &u) == MC_OK) {
            mc_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.hdr = *h;
            ev.type = mc_nodes_set_user(&r->nodes, h->from, &u, now) == MC_ERR_AUTH ? MC_EVT_KEY_MISMATCH : MC_EVT_NODE;
            emit(r, &ev);
        }
        if (d->want_response && (to_us || bcast))
            maybe_reply_nodeinfo(r, h, pki ? 0 : chidx, now);
    }

    if ((to_us || bcast) && !consumed) {
        mc_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = MC_EVT_RX;
        ev.hdr = *h;
        ev.data = d;
        ev.pki = pki;
        ev.channel_index = pki ? -1 : chidx;
        ev.snr = snr;
        ev.rssi = rssi;
        emit(r, &ev);
    }
}

void mc_router_rx(mc_router_t *r, const uint8_t *frame, size_t len, float snr, int16_t rssi)
{
    mc_header_t h;
    if (!r || !frame || len > MC_MAX_FRAME_LEN || mc_header_decode(frame, len, &h) != MC_OK) {
        if (r)
            r->stats.rx_bad++;
        return;
    }
    const uint32_t now = now_ms(r);
    const uint32_t air = mc_airtime_ms(&r->modem, (uint32_t)len);
    mc_airtime_log_rx(&r->air, now / 1000u, air);
    r->stats.rx_good++;

    /* while this frame was on air we could not hear an ACK: push the retransmission timers */
    pending_extend(r, 0, air);

    if (h.from == r->cfg.node_num) {
        /* our own packet relayed by someone: an implicit ACK */
        mc_pending_t *p = pending_find(r, h.id);
        if (p) {
            mc_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = MC_EVT_DELIVERED;
            ev.hdr = h;
            ev.id = h.id;
            ev.implicit = true;
            ev.snr = snr;
            ev.rssi = rssi;
            mc_wipe(p, sizeof(*p));
            emit(r, &ev);
        }
        r->stats.rx_dupe++;
        return;
    }

    bool upgraded = false;
    if (hist_check(r, &h, now, &upgraded)) {
        r->stats.rx_dupe++;
        int q = txq_find(r, h.from, h.id);
        if (upgraded && q >= 0 && r->txq[q].kind == MC_TX_RELAY && h.hop_limit > 0) {
            /* a copy with more hops left: relay that one instead of the queued one */
            uint32_t due = r->txq[q].due_ms;
            txq_remove(r, q);
            perhaps_rebroadcast(r, &h, frame, len, snr);
            int q2 = txq_find(r, h.from, h.id);
            if (q2 >= 0)
                r->txq[q2].due_ms = due;
            return;
        }
        if (h.hop_start > 0 && h.hop_start == h.hop_limit) {
            /* the original sender repeats it (its ACK got lost): handle it again if nothing is queued */
            if (q < 0) {
                meshtastic_Data d;
                bool pki;
                int chidx;
                if (h.to == r->cfg.node_num) {
                    if (h.want_ack && try_decode(r, &h, frame + MC_HEADER_LEN, len - MC_HEADER_LEN, &d, &pki, &chidx) ==
                                          MC_OK)
                        /* stock answers a repeated duplicate with a hop-0 ACK, never with want_ack */
                        send_ack_nak(r, meshtastic_Routing_Error_NONE, h.from, h.id, pki ? 0 : chidx, 0, false);
                } else {
                    perhaps_rebroadcast(r, &h, frame, len, snr);
                }
            }
        } else {
            cancel_relay(r, h.from, h.id); /* someone else relayed it already (CLIENT role) */
        }
        return;
    }

    meshtastic_Data d;
    bool pki = false;
    int chidx = -1;
    if (try_decode(r, &h, frame + MC_HEADER_LEN, len - MC_HEADER_LEN, &d, &pki, &chidx) == MC_OK) {
        handle_decoded(r, &h, &d, pki, chidx, snr, rssi, now);
        mc_wipe(&d, sizeof(d));
    } else {
        r->stats.rx_undecoded++;
        if (h.to == r->cfg.node_num && h.want_ack) {
            const mc_node_t *src = mc_nodes_find(&r->nodes, h.from);
            meshtastic_Routing_Error err = (h.channel == 0 && (!src || !src->has_public_key))
                                               ? meshtastic_Routing_Error_PKI_UNKNOWN_PUBKEY
                                               : meshtastic_Routing_Error_NO_CHANNEL;
            send_ack_nak(r, err, h.from, h.id, 0, mc_router_response_hop_limit(r, &h), false);
        }
    }
    perhaps_rebroadcast(r, &h, frame, len, snr);
}

/* ---------------------------------------------------------------- timers and the radio */

void mc_router_tx_done(mc_router_t *r, bool ok)
{
    if (!r || r->tx_current < 0)
        return;
    mc_tx_item_t *t = &r->txq[r->tx_current];
    if (ok) {
        mc_airtime_log_tx(&r->air, now_sec(r), mc_airtime_ms(&r->modem, t->len));
        if (t->kind == MC_TX_RELAY)
            r->stats.tx_relay++;
        else if (t->kind == MC_TX_ACK)
            r->stats.tx_ack++;
        else
            r->stats.tx_own++;
    }
    txq_remove(r, r->tx_current);
    r->tx_current = -1;
}

static void run_retransmissions(mc_router_t *r, uint32_t now)
{
    for (size_t i = 0; i < MC_PENDING_LEN; i++) {
        mc_pending_t *p = &r->pending[i];
        if (!p->used || !reached(now, p->next_ms))
            continue;
        bool on_air = r->tx_current >= 0 && r->txq[r->tx_current].hdr.id == p->id &&
                      r->txq[r->tx_current].hdr.from == r->cfg.node_num;
        if (on_air || txq_find(r, r->cfg.node_num, p->id) >= 0) {
            p->next_ms = now + mc_router_retransmit_ms(r, p->len);
        } else if (p->retries_left == 0 && p->quiet) {
            mc_wipe(p, sizeof(*p));
        } else if (p->retries_left == 0) {
            mc_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = MC_EVT_FAILED;
            ev.id = p->id;
            ev.error = meshtastic_Routing_Error_MAX_RETRANSMIT;
            mc_header_decode(p->frame, p->len, &ev.hdr);
            mc_wipe(p, sizeof(*p));
            emit(r, &ev);
        } else {
            if (budget_allows(r, now / 1000u, p->len)) {
                mc_header_t h;
                mc_header_decode(p->frame, p->len, &h);
                (void)txq_add(r, MC_TX_OWN, &h, p->frame, p->len, now + own_tx_delay(r), 0.0f);
            }
            p->retries_left--;
            p->next_ms = now + mc_router_retransmit_ms(r, p->len);
        }
    }
}

static void run_transmit(mc_router_t *r, uint32_t now)
{
    if (r->tx_current >= 0)
        return;
    int best = -1;
    for (int i = 0; i < (int)MC_TXQ_LEN; i++) {
        mc_tx_item_t *t = &r->txq[i];
        if (!t->used || !reached(now, t->due_ms))
            continue;
        if (best < 0 || (t->kind == MC_TX_ACK && r->txq[best].kind != MC_TX_ACK) ||
            (t->kind == r->txq[best].kind && (int32_t)(t->due_ms - r->txq[best].due_ms) < 0))
            best = i;
    }
    if (best < 0)
        return;
    mc_tx_item_t *t = &r->txq[best];
    if (r->radio.channel_busy && r->radio.channel_busy(r->radio.ctx)) {
        /* listen before talk: someone is sending, wait a new contention delay */
        t->due_ms = now + (t->kind == MC_TX_RELAY ? relay_tx_delay(r, t->rx_snr) : own_tx_delay(r));
        r->stats.tx_busy_retry++;
        return;
    }
    if (!r->radio.transmit || r->radio.transmit(r->radio.ctx, t->frame, t->len) != 0) {
        txq_remove(r, best);
        return;
    }
    r->tx_current = best;
}

uint32_t mc_router_poll(mc_router_t *r)
{
    const uint32_t now = now_ms(r);
    run_retransmissions(r, now);
    run_transmit(r, now);
    uint32_t wait = 1000;
    for (size_t i = 0; i < MC_TXQ_LEN; i++)
        if (r->txq[i].used && (int)i != r->tx_current) {
            uint32_t d = reached(now, r->txq[i].due_ms) ? 1 : r->txq[i].due_ms - now;
            if (d < wait)
                wait = d;
        }
    for (size_t i = 0; i < MC_PENDING_LEN; i++)
        if (r->pending[i].used) {
            uint32_t d = reached(now, r->pending[i].next_ms) ? 1 : r->pending[i].next_ms - now;
            if (d < wait)
                wait = d;
        }
    return wait;
}

/* ---------------------------------------------------------------- setup */

void mc_router_config_default(mc_router_config_t *cfg, mc_node_num_t node_num)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->node_num = node_num;
    cfg->hop_limit = MC_HOP_RELIABLE;
    cfg->rebroadcast = true;
    cfg->ok_to_mqtt = false;
    cfg->region = &mc_region_eu868;
    cfg->preset = MC_PRESET_LONG_FAST;
}

static void update_radio(mc_router_t *r)
{
    const char *preset = mc_preset_name(r->cfg.preset);
    const char *name = r->channel_count ? r->channels[0].name : "";
    r->freq_slot = mc_slot_for(r->cfg.region, r->modem.bw_hz, r->cfg.channel_num, name, preset);
    r->freq_hz = mc_slot_freq_hz(r->cfg.region, r->modem.bw_hz, r->freq_slot);
}

mc_status_t mc_router_init(mc_router_t *r, const mc_router_config_t *cfg, const mc_platform_t *plat,
                           const mc_radio_ops_t *radio, mc_event_cb_t cb, void *cb_user, mc_node_t *node_storage,
                           size_t node_cap, mc_history_entry_t *history_storage, size_t history_cap)
{
    if (!r || !cfg || !plat || !plat->crypto || !plat->random || !plat->clock || !radio || !node_storage ||
        !history_storage || !node_cap || !history_cap || cfg->node_num == 0 || cfg->node_num == MC_BROADCAST)
        return MC_ERR_ARG;
    memset(r, 0, sizeof(*r));
    r->cfg = *cfg;
    if (!r->cfg.region)
        r->cfg.region = &mc_region_eu868;
    if (r->cfg.hop_limit > MC_HOP_MAX)
        r->cfg.hop_limit = MC_HOP_RELIABLE;
    r->plat = *plat;
    r->radio = *radio;
    r->cb = cb;
    r->cb_user = cb_user;
    r->tx_current = -1;
    if (mc_preset_modem(r->cfg.preset, &r->modem) != MC_OK)
        return MC_ERR_ARG;
    r->slot_time_ms = mc_slot_time_ms(&r->modem);
    mc_nodes_init(&r->nodes, node_storage, node_cap);
    r->history = history_storage;
    r->history_cap = history_cap;
    memset(history_storage, 0, history_cap * sizeof(*history_storage));
    mc_airtime_init(&r->air, r->cfg.region->duty_cycle_permille);
    mc_airtime_sync(&r->air, now_sec(r));
    mc_status_t st = mc_channel_setup_default(&r->channels[0], mc_preset_name(r->cfg.preset));
    if (st != MC_OK)
        return st;
    r->channel_count = 1;
    update_radio(r);
    return MC_OK;
}

mc_radio_config_t mc_router_radio_config(const mc_router_t *r)
{
    mc_radio_config_t c;
    c.freq_hz = r->freq_hz;
    c.modem = r->modem;
    c.tx_power_dbm = r->cfg.region->power_limit_dbm;
    return c;
}

mc_status_t mc_router_set_private_key(mc_router_t *r, const uint8_t priv[32])
{
    uint8_t k[32];
    memcpy(k, priv, 32);
    mc_status_t st = mc_pki_public_key(r->plat.crypto, k, r->pub);
    if (st == MC_OK) {
        memcpy(r->priv, k, 32);
        r->has_keys = true;
    }
    mc_wipe(k, sizeof(k));
    return st;
}

mc_status_t mc_router_set_channel(mc_router_t *r, uint8_t index, const char *name, const uint8_t *psk, size_t psk_len,
                                  bool aead)
{
    if (index >= MC_MAX_CHANNELS || index > r->channel_count)
        return MC_ERR_ARG;
    mc_channel_t ch;
    mc_status_t st;
    if (psk_len == 0 && index > 0) /* a secondary without a key uses the primary's (stock) */
        st = mc_channel_setup(&ch, name, r->channels[0].key, (size_t)r->channels[0].key_len, aead,
                              mc_preset_name(r->cfg.preset));
    else
        st = mc_channel_setup(&ch, name, psk, psk_len, aead, mc_preset_name(r->cfg.preset));
    if (st != MC_OK)
        return st;
    r->channels[index] = ch;
    mc_wipe(&ch, sizeof(ch));
    if (index == r->channel_count)
        r->channel_count++;
    if (index == 0)
        update_radio(r);
    return MC_OK;
}

mc_status_t mc_router_send(mc_router_t *r, mc_node_num_t to, uint8_t channel_index, meshtastic_Data *d, bool want_ack,
                           mc_packet_id_t *id_out)
{
    if (!r)
        return MC_ERR_ARG;
    send_args_t a = {to, channel_index, d, want_ack, r->cfg.hop_limit, MC_TX_OWN};
    return send_internal(r, &a, id_out);
}

mc_status_t mc_router_send_text(mc_router_t *r, mc_node_num_t to, uint8_t channel_index, const char *utf8,
                                bool want_ack, mc_packet_id_t *id_out)
{
    meshtastic_Data d;
    mc_status_t st = mc_data_text(&d, utf8, utf8 ? strlen(utf8) : 0);
    if (st != MC_OK)
        return st;
    return mc_router_send(r, to, channel_index, &d, want_ack, id_out);
}

mc_status_t mc_router_send_nodeinfo(mc_router_t *r, mc_node_num_t to, uint8_t channel_index, bool want_response)
{
    if (!r || !r->cfg.has_owner)
        return MC_ERR_ARG;
    meshtastic_User u = r->cfg.owner;
    mc_user_id_for(r->cfg.node_num, u.id);
    if (r->has_keys) {
        u.public_key.size = 32;
        memcpy(u.public_key.bytes, r->pub, 32);
    }
    meshtastic_Data d;
    mc_status_t st = mc_data_nodeinfo(&d, &u, want_response);
    if (st != MC_OK)
        return st;
    st = mc_router_send(r, to, channel_index, &d, false, NULL);
    if (st == MC_OK) {
        r->last_nodeinfo_ms = now_ms(r);
        r->sent_nodeinfo = true;
    }
    return st;
}

mc_budget_state_t mc_router_budget(mc_router_t *r)
{
    return mc_airtime_budget(&r->air, now_sec(r), 0, false);
}

void mc_router_wipe(mc_router_t *r)
{
    mc_wipe(r->priv, sizeof(r->priv));
    mc_wipe(r->pub, sizeof(r->pub));
    r->has_keys = false;
    mc_wipe(r->channels, sizeof(r->channels));
    r->channel_count = 0;
    mc_nodes_wipe(&r->nodes);
    mc_wipe(r->history, r->history_cap * sizeof(*r->history));
    mc_wipe(r->txq, sizeof(r->txq));
    mc_wipe(r->pending, sizeof(r->pending));
    r->tx_current = -1;
}
