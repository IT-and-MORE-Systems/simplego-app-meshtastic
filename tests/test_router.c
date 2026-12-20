/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 * Mesh logic on the fake radio: duplicate suppression, hop limit, relay cancelling, want_ack with
 * retries, implicit ACK, PKI direct messages with ACK, NodeInfo, the transmit budget, listen before
 * talk, the ACK of a text DM asking for an ACK itself, and a stock packet fed through the whole receive
 * path. */
#include "fake_radio.h"
#include "vectors/reference_vectors.h"

static fr_medium_t M;
static fr_node_t N[6];

static void keys_for(fr_node_t *n, uint8_t seed)
{
    uint8_t priv[32];
    for (int i = 0; i < 32; i++)
        priv[i] = (uint8_t)(seed * 31 + i * 7 + 1);
    CHECK_EQ(mc_router_set_private_key(&n->router, priv), MC_OK);
}

static void test_hop_limit(void)
{
    for (uint8_t hl = 1; hl <= 3; hl++) {
        fr_medium_init(&M, 1000);
        mc_router_config_t cfg;
        mc_router_config_default(&cfg, 0);
        cfg.hop_limit = hl;
        fr_node_t *a = fr_add_node(&M, &N[0], 0x0a0a0a01, 1, &cfg);
        fr_node_t *b = fr_add_node(&M, &N[1], 0x0b0b0b02, 2, NULL);
        fr_node_t *c = fr_add_node(&M, &N[2], 0x0c0c0c03, 3, NULL);
        fr_node_t *d = fr_add_node(&M, &N[3], 0x0d0d0d04, 4, NULL);
        fr_link(&M, a, b, 5);
        fr_link(&M, b, c, 5);
        fr_link(&M, c, d, 5);
        CHECK_EQ(mc_router_send_text(&a->router, MC_BROADCAST, 0, "hop test", false, NULL), MC_OK);
        fr_run(&M, 60000);
        char exp[64], ours[64], name[64];
        snprintf(exp, sizeof(exp), "B=1 C=1 D=%d", hl >= 2 ? 1 : 0);
        snprintf(ours, sizeof(ours), "B=%d C=%d D=%d", b->ev_rx, c->ev_rx, d->ev_rx);
        snprintf(name, sizeof(name), "flooding on a line A-B-C-D, hop limit %u", hl);
        kat(name, exp, ours);
        if (hl >= 2)
            CHECK_EQ(d->last_rx_hdr.hop_limit, hl - 2); /* two relays took one hop each */
    }
}

static void test_duplicates(void)
{
    fr_medium_init(&M, 1000);
    fr_node_t *a = fr_add_node(&M, &N[0], 0x1a000001, 11, NULL);
    fr_node_t *b = fr_add_node(&M, &N[1], 0x1b000002, 12, NULL);
    fr_node_t *c = fr_add_node(&M, &N[2], 0x1c000003, 13, NULL);
    fr_node_t *d = fr_add_node(&M, &N[3], 0x1d000004, 14, NULL);
    fr_link(&M, a, b, -10);
    fr_link(&M, a, c, 8);
    fr_link(&M, b, c, 3);
    fr_link(&M, b, d, 3);
    fr_link(&M, c, d, 3);
    CHECK_EQ(mc_router_send_text(&a->router, MC_BROADCAST, 0, "dup test", false, NULL), MC_OK);
    fr_run(&M, 60000);
    char ours[96];
    uint32_t relays = b->router.stats.tx_relay + c->router.stats.tx_relay + d->router.stats.tx_relay;
    uint32_t cancels = b->router.stats.tx_relay_canceled + c->router.stats.tx_relay_canceled +
                       d->router.stats.tx_relay_canceled;
    snprintf(ours, sizeof(ours), "rx B=%d C=%d D=%d", b->ev_rx, c->ev_rx, d->ev_rx);
    kat("each node delivers a flooded message once", "rx B=1 C=1 D=1", ours);
    CHECK(relays + cancels == 3); /* every node either relayed or cancelled because it heard a relay first */
    CHECK(cancels >= 1);
    /* B heard A at -10 dB, C at +8 dB: the weaker link relays first (smaller contention window) */
    CHECK_EQ(b->router.stats.tx_relay, 1);
    snprintf(ours, sizeof(ours), "relays=%u cancelled=%u", relays, cancels);
    kat("a relay heard from a neighbour cancels our own (CLIENT role)", "relays=2 cancelled=1", ours);

    /* the same frame twice straight into a router */
    fr_medium_init(&M, 1000);
    fr_node_t *x = fr_add_node(&M, &N[4], 0x2a000001, 21, NULL);
    fr_node_t *y = fr_add_node(&M, &N[5], 0x2b000002, 22, NULL);
    (void)y;
    mc_router_t *rx = &x->router;
    meshtastic_Data dd;
    mc_data_text(&dd, "twice", 5);
    mc_data_mark_outgoing(&dd, false);
    uint8_t plain[64], frame[128];
    size_t pn = 0, en = 0;
    mc_data_encode(&dd, plain, sizeof(plain), &pn);
    mc_header_t h = {MC_BROADCAST, 0x2b000002, 0x12345678, 2, 3, false, false, rx->channels[0].hash, 0, 0x02};
    mc_channel_encrypt(&g_crypto, &rx->channels[0], h.from, h.to, h.id, plain, pn, frame + 16, sizeof(frame) - 16, &en);
    int fl = mc_frame_build(&h, frame + 16, en, frame, sizeof(frame));
    mc_router_rx(rx, frame, (size_t)fl, 4, -90);
    mc_router_rx(rx, frame, (size_t)fl, 4, -90);
    snprintf(ours, sizeof(ours), "events=%d dupes=%u", x->ev_rx, rx->stats.rx_dupe);
    kat("same frame received twice", "events=1 dupes=1", ours);
}

static void test_implicit_ack_and_retries(void)
{
    fr_medium_init(&M, 1000);
    fr_node_t *a = fr_add_node(&M, &N[0], 0x3a000001, 31, NULL);
    fr_node_t *b = fr_add_node(&M, &N[1], 0x3b000002, 32, NULL);
    fr_node_t *c = fr_add_node(&M, &N[2], 0x3c000003, 33, NULL);
    fr_link(&M, a, b, 2);
    fr_link(&M, b, c, 2);
    mc_packet_id_t id = 0;
    CHECK_EQ(mc_router_send_text(&a->router, MC_BROADCAST, 0, "want ack broadcast", true, &id), MC_OK);
    fr_run(&M, 30000);
    char ours[96];
    snprintf(ours, sizeof(ours), "delivered=%d implicit=%d id_match=%d sent=%d", a->ev_delivered,
             a->ev_delivered_implicit, a->last_event_id == id, a->tx_count);
    kat("broadcast with want_ack: implicit ACK when B relays it", "delivered=1 implicit=1 id_match=1 sent=1", ours);

    /* nobody hears A: a direct message is tried 5 times, then MAX_RETRANSMIT */
    fr_medium_init(&M, 1000);
    a = fr_add_node(&M, &N[0], 0x3a000001, 34, NULL);
    b = fr_add_node(&M, &N[1], 0x3b000002, 35, NULL);
    keys_for(a, 1);
    keys_for(b, 2);
    fr_link(&M, a, b, 2);
    CHECK_EQ(mc_router_send_nodeinfo(&b->router, MC_BROADCAST, 0, false), MC_OK);
    fr_run(&M, 20000);
    fr_unlink(&M, a, b);
    int before = a->tx_count;
    CHECK_EQ(mc_router_send_text(&a->router, b->router.cfg.node_num, 0, "anyone?", true, &id), MC_OK);
    fr_run(&M, 600000);
    snprintf(ours, sizeof(ours), "attempts=%d failed=%d error=%d", a->tx_count - before, a->ev_failed, (int)a->last_error);
    char exp[96];
    snprintf(exp, sizeof(exp), "attempts=5 failed=1 error=%d", (int)meshtastic_Routing_Error_MAX_RETRANSMIT);
    kat("direct message without an answer: attempts, then MAX_RETRANSMIT", exp, ours);
}

static void test_pki_dm(void)
{
    fr_medium_init(&M, 1000);
    fr_node_t *a = fr_add_node(&M, &N[0], 0x4a000001, 41, NULL);
    fr_node_t *b = fr_add_node(&M, &N[1], 0x4b000002, 42, NULL);
    fr_node_t *c = fr_add_node(&M, &N[2], 0x4c000003, 43, NULL);
    keys_for(a, 3);
    keys_for(b, 4);
    keys_for(c, 5);
    fr_link(&M, a, b, 1);
    fr_link(&M, b, c, 1);

    /* without B's key a direct text is refused (no legacy DM) */
    mc_packet_id_t id = 0;
    CHECK_EQ(mc_router_send_text(&a->router, b->router.cfg.node_num, 0, "too early", true, &id), MC_ERR_NO_KEY);

    /* A asks for NodeInfo; B answers with its own (and its key) */
    CHECK_EQ(mc_router_send_nodeinfo(&a->router, MC_BROADCAST, 0, true), MC_OK);
    fr_run(&M, 30000);
    const mc_node_t *bn = mc_nodes_find(&a->router.nodes, b->router.cfg.node_num);
    CHECK(bn && bn->has_public_key && memcmp(bn->public_key, b->router.pub, 32) == 0);
    const mc_node_t *an = mc_nodes_find(&b->router.nodes, a->router.cfg.node_num);
    char ours[128];
    snprintf(ours, sizeof(ours), "A knows B's key=%d B knows A's key=%d", bn && bn->has_public_key,
             an && an->has_public_key);
    kat("NodeInfo with want_response is answered; both keys known", "A knows B's key=1 B knows A's key=1", ours);

    CHECK_EQ(mc_router_send_text(&a->router, b->router.cfg.node_num, 0, "secret hello", true, &id), MC_OK);
    int arx = b->ev_rx;
    fr_run(&M, 30000);
    snprintf(ours, sizeof(ours), "B rx=%d pki=%d text=%.*s A delivered=%d implicit=%d", b->ev_rx - arx, b->last_rx_pki,
             (int)b->last_rx.payload.size, (const char *)b->last_rx.payload.bytes, a->ev_delivered,
             a->ev_delivered_implicit);
    kat("PKI direct message A->B with ACK", "B rx=1 pki=1 text=secret hello A delivered=1 implicit=0", ours);
    CHECK_EQ(b->last_rx_hdr.channel, 0);

    /* C hears the DM via B but cannot read it, and does not deliver it */
    CHECK_EQ(c->ev_rx, 1); /* only A's NodeInfo broadcast */

    /* B -> A as well */
    CHECK_EQ(mc_router_send_text(&b->router, a->router.cfg.node_num, 0, "and back", true, NULL), MC_OK);
    fr_run(&M, 30000);
    snprintf(ours, sizeof(ours), "pki=%d text=%.*s B delivered=%d", a->last_rx_pki, (int)a->last_rx.payload.size,
             (const char *)a->last_rx.payload.bytes, b->ev_delivered);
    kat("PKI direct message B->A with ACK", "pki=1 text=and back B delivered=1", ours);

    /* a NodeInfo from B with another key is dropped (trust on first use) */
    meshtastic_User u = b->router.cfg.owner;
    mc_user_id_for(b->router.cfg.node_num, u.id);
    u.public_key.size = 32;
    memset(u.public_key.bytes, 0x42, 32);
    CHECK_EQ(mc_nodes_set_user(&a->router.nodes, b->router.cfg.node_num, &u, M.now), MC_ERR_AUTH);
}

static void test_budget(void)
{
    fr_medium_init(&M, 1000);
    fr_node_t *a = fr_add_node(&M, &N[0], 0x5a000001, 51, NULL);
    fr_node_t *b = fr_add_node(&M, &N[1], 0x5b000002, 52, NULL); /* not linked: A sends alone */
    char text[201];
    memset(text, 'b', 200);
    text[200] = 0;
    int sent = 0;
    mc_status_t st = MC_OK;
    while (sent < 1000) {
        st = mc_router_send_text(&a->router, MC_BROADCAST, 0, text, false, NULL);
        if (st != MC_OK)
            break;
        sent++;
        /* wait until it is on air and done: the budget counts airtime when a frame went out */
        for (int w = 0; w < 100 && (a->tx_count < sent || a->transmitting); w++)
            fr_run(&M, 500);
    }
    mc_budget_state_t s = mc_router_budget(&a->router);
    uint32_t frame_ms = mc_airtime_ms(&a->router.modem, 16u + 200u + 7u);
    char exp[96], ours[96];
    snprintf(ours, sizeof(ours), "%s used<=limit=%d limit=%u", mc_status_name(st), s.used_ms <= s.limit_ms, s.limit_ms);
    kat("EU868: a frame that would cross 10 % of the hour is refused", "transmit budget used up used<=limit=1 limit=360000",
        ours);
    snprintf(exp, sizeof(exp), "%u", 360000u / frame_ms);
    snprintf(ours, sizeof(ours), "%d", sent);
    kat("frames of 223 bytes sent before the refusal", exp, ours);
    CHECK(s.used_ms + frame_ms > s.limit_ms);
    CHECK(mc_airtime_budget(&a->router.air, M.now / 1000u, frame_ms, false).silent_minutes > 0);

    /* frames queued together: their airtime is reserved, so a burst cannot cross the line either */
    fr_medium_t m2;
    fr_node_t c_store;
    fr_medium_init(&m2, 1000);
    fr_node_t *c = fr_add_node(&m2, &c_store, 0x5c000003, 53, NULL);
    int first = 0;
    while (first < 186) {
        CHECK_EQ(mc_router_send_text(&c->router, MC_BROADCAST, 0, text, false, NULL), MC_OK);
        first++;
        for (int w = 0; w < 100 && (c->tx_count < first || c->transmitting); w++)
            fr_run(&m2, 500);
    }
    int burst_ok = 0;
    for (int i = 0; i < 4; i++)
        burst_ok += mc_router_send_text(&c->router, MC_BROADCAST, 0, text, false, NULL) == MC_OK;
    fr_run(&m2, 30000);
    s = mc_router_budget(&c->router);
    snprintf(ours, sizeof(ours), "accepted=%d used<=limit=%d", burst_ok, s.used_ms <= s.limit_ms);
    snprintf(exp, sizeof(exp), "accepted=%u used<=limit=1", (360000u - 186u * frame_ms) / frame_ms);
    kat("burst of 4 frames with room for 2: queued airtime is reserved", exp, ours);
    /* another node's budget is its own */
    CHECK_EQ(mc_router_send_text(&b->router, MC_BROADCAST, 0, "b is fine", false, NULL), MC_OK);
    /* an hour later the budget is free again */
    M.now += 3600u * 1000u;
    s = mc_router_budget(&a->router);
    CHECK(s.allowed && s.used_ms == 0);
    CHECK_EQ(mc_router_send_text(&a->router, MC_BROADCAST, 0, "again", false, NULL), MC_OK);
}

static void test_listen_before_talk(void)
{
    fr_medium_init(&M, 1000);
    fr_node_t *a = fr_add_node(&M, &N[0], 0x6a000001, 61, NULL);
    fr_node_t *b = fr_add_node(&M, &N[1], 0x6b000002, 62, NULL);
    fr_link(&M, a, b, 0);
    a->force_busy = true;
    CHECK_EQ(mc_router_send_text(&a->router, MC_BROADCAST, 0, "wait", false, NULL), MC_OK);
    fr_run(&M, 10000);
    char ours[64];
    snprintf(ours, sizeof(ours), "sent=%d retries>0=%d", a->tx_count, a->router.stats.tx_busy_retry > 0);
    kat("channel busy: the send waits", "sent=0 retries>0=1", ours);
    a->force_busy = false;
    fr_run(&M, 10000);
    CHECK_EQ(a->tx_count, 1);
    CHECK_EQ(b->ev_rx, 1);
}

static void test_stock_frame(void)
{
    /* The stock PKI packet of the firmware's test_PKC, through the whole receive path. */
    const ref_published_pki_t *p = &REF_PUBLISHED_PKI[0];
    fr_medium_init(&M, 1000);
    fr_node_t *x = fr_add_node(&M, &N[0], 0x7a6d648cu, 71, NULL);
    uint8_t priv[32], pub[32], frame[128];
    hex2bin(p->recipient_private, priv, 32);
    hex2bin(p->sender_public, pub, 32);
    size_t fn = hex2bin(p->frame, frame, sizeof(frame));
    CHECK_EQ(mc_router_set_private_key(&x->router, priv), MC_OK);
    mc_node_t *s = mc_nodes_get_or_add(&x->router.nodes, p->from, M.now);
    s->has_public_key = true;
    memcpy(s->public_key, pub, 32);
    mc_router_rx(&x->router, frame, fn, 6, -80);
    char ours[96];
    snprintf(ours, sizeof(ours), "rx=%d pki=%d port=%d text=%.*s", x->ev_rx, x->last_rx_pki, (int)x->last_rx.portnum,
             (int)x->last_rx.payload.size, (const char *)x->last_rx.payload.bytes);
    kat("stock PKI packet through the receive path", "rx=1 pki=1 port=1 text=test", ours);
    /* it asked for an ACK: one is queued */
    int acks = 0;
    for (size_t i = 0; i < MC_TXQ_LEN; i++)
        acks += x->router.txq[i].used && x->router.txq[i].kind == MC_TX_ACK && x->router.txq[i].hdr.to == p->from;
    CHECK_EQ(acks, 1);
    const mc_node_t *n = mc_nodes_find(&x->router.nodes, p->from);
    CHECK(n && n->hops_away == 0 && n->snr == 6.0f);
}

/* "<from>-><to> ch=0x.. want_ack=. hop_limit=. hop_start=. relay=0x.. next_hop=0x.." for a logged frame */
static void hdr_str(const mc_header_t *h, char *out, size_t cap)
{
    snprintf(out, cap, "%08x->%08x ch=0x%02x want_ack=%d hop_limit=%u hop_start=%u relay=0x%02x next_hop=0x%02x",
             (unsigned)h->from, (unsigned)h->to, h->channel, h->want_ack, h->hop_limit, h->hop_start, h->relay_node,
             h->next_hop);
}

static int count_pending(const fr_node_t *n)
{
    int c = 0;
    for (size_t i = 0; i < MC_PENDING_LEN; i++)
        c += n->router.pending[i].used;
    return c;
}

/* Two stock 2.7.26 (Heltec V1) nodes on the bench, 2026-12-19, LongFast default channel, hop limit 3. Their node
 * numbers are replaced here by 0x5a00001c (A) and 0x5b000024 (B); the last bytes, which are the relay bytes 0x1c and
 * 0x24, are the real ones. A text DM with want_ack went A -> B as PKI; the debug log of B and of A showed
 *   DM:        A -> B WantAck=1 HopLim=3 Ch=0x0 hopStart=3 relay=0x1c           (no next_hop)
 *   ACK:       B -> A WantAck=1 HopLim=2 Ch=0x8 hopStart=2 relay=0x24           (the ACK asks for an ACK)
 *   ACK of it: A -> B WantAck=0 HopLim=0 Ch=0x8 (hop_start 0, so relay and next_hop read as 0)
 * Stock rule: firmware 2.8.3 src/mesh/ReliableRouter.cpp:131-141 and :318-345 (shouldSuccessAckWithWantAck). */
static void test_ack_wants_ack(void)
{
    fr_medium_init(&M, 1000);
    fr_node_t *a = fr_add_node(&M, &N[0], 0x5a00001c, 91, NULL);
    fr_node_t *b = fr_add_node(&M, &N[1], 0x5b000024, 92, NULL);
    keys_for(a, 6);
    keys_for(b, 7);
    fr_link(&M, a, b, 10);
    CHECK_EQ(mc_router_send_nodeinfo(&a->router, MC_BROADCAST, 0, true), MC_OK);
    fr_run(&M, 30000);
    const mc_node_t *bn = mc_nodes_find(&a->router.nodes, b->router.cfg.node_num);
    CHECK(bn && bn->has_public_key);

    /* 1. text DM with want_ack: DM, ACK that asks for an ACK, ACK of that ACK */
    M.tx_n = 0;
    int adel = a->ev_delivered, bdel = b->ev_delivered;
    CHECK_EQ(mc_router_send_text(&a->router, b->router.cfg.node_num, 0, "apps03 dm a1", true, NULL), MC_OK);
    fr_run(&M, 60000);
    CHECK_EQ(M.tx_n, 3);
    char ours[160];
    hdr_str(&M.tx_hdr[0], ours, sizeof(ours));
    kat("text DM A->B: header of the DM", "5a00001c->5b000024 ch=0x00 want_ack=1 hop_limit=3 hop_start=3 relay=0x1c next_hop=0x00",
        ours);
    hdr_str(&M.tx_hdr[1], ours, sizeof(ours));
    kat("text DM: the ACK asks for an ACK itself (stock ReliableRouter.cpp:318-345)",
        "5b000024->5a00001c ch=0x08 want_ack=1 hop_limit=2 hop_start=2 relay=0x24 next_hop=0x00", ours);
    hdr_str(&M.tx_hdr[2], ours, sizeof(ours));
    kat("text DM: the ACK of the ACK is a hop-0 ACK without want_ack",
        "5a00001c->5b000024 ch=0x08 want_ack=0 hop_limit=0 hop_start=0 relay=0x00 next_hop=0x00", ours);
    snprintf(ours, sizeof(ours), "A delivered=%d B events=%d pending A=%d B=%d", a->ev_delivered - adel,
             b->ev_delivered - bdel, count_pending(a), count_pending(b));
    kat("text DM: A is told once, the ACK of the ACK stops B's retries silently", "A delivered=1 B events=0 pending A=0 B=0",
        ours);

    /* 2. a reply (reply_id set) is a text too: its ACK asks for an ACK */
    meshtastic_Data d;
    CHECK_EQ(mc_data_reaction(&d, "\xF0\x9F\x91\x8D", 0x1234), MC_OK);
    M.tx_n = 0;
    CHECK_EQ(mc_router_send(&a->router, b->router.cfg.node_num, 0, &d, true, NULL), MC_OK);
    fr_run(&M, 60000);
    CHECK_EQ(M.tx_n, 3);
    snprintf(ours, sizeof(ours), "ACK want_ack=%d hop_limit=%u", M.tx_hdr[1].want_ack, M.tx_hdr[1].hop_limit);
    kat("text DM with reply_id: the ACK asks for an ACK", "ACK want_ack=1 hop_limit=2", ours);

    /* 3. a direct message of another port gets a plain ACK */
    memset(&d, 0, sizeof(d));
    d.portnum = meshtastic_PortNum_PRIVATE_APP;
    d.payload.size = 2;
    memcpy(d.payload.bytes, "hi", 2);
    M.tx_n = 0;
    CHECK_EQ(mc_router_send(&a->router, b->router.cfg.node_num, 0, &d, true, NULL), MC_OK);
    fr_run(&M, 60000);
    CHECK_EQ(M.tx_n, 2);
    snprintf(ours, sizeof(ours), "ACK want_ack=%d hop_limit=%u frames=%d", M.tx_hdr[1].want_ack, M.tx_hdr[1].hop_limit,
             M.tx_n);
    kat("direct message of another port: plain ACK", "ACK want_ack=0 hop_limit=2 frames=2", ours);

    /* 4. a broadcast text with want_ack is not answered at all */
    M.tx_n = 0;
    CHECK_EQ(mc_router_send_text(&a->router, MC_BROADCAST, 0, "apps03 ch a1", true, NULL), MC_OK);
    fr_run(&M, 60000);
    int from_b = 0;
    for (int i = 0; i < M.tx_n; i++)
        from_b += M.tx_node[i] == 1 && M.tx_hdr[i].to == a->router.cfg.node_num;
    CHECK_EQ(from_b, 0);

    /* 5. the ACK of the ACK is lost: B repeats its ACK like any want_ack packet (5 attempts), then stops quietly */
    M.tx_n = 0;
    bdel = b->ev_delivered;
    int bfail = b->ev_failed;
    CHECK_EQ(mc_router_send_text(&a->router, b->router.cfg.node_num, 0, "apps03 dm a2", true, NULL), MC_OK);
    while (M.tx_n < 2)
        fr_run(&M, 5);
    M.link[0][1] = false; /* nothing A sends reaches B any more: the ACK of the ACK is lost */
    fr_run(&M, 300000);
    int acks = 0;
    for (int i = 0; i < M.tx_n; i++)
        acks += M.tx_node[i] == 1 && M.tx_hdr[i].want_ack;
    snprintf(ours, sizeof(ours), "ACK attempts=%d B events=%d failed=%d pending B=%d", acks, b->ev_delivered - bdel,
             b->ev_failed - bfail, count_pending(b));
    kat("ACK of the ACK lost: five attempts, no event", "ACK attempts=5 B events=0 failed=0 pending B=0", ours);
}

/* A repeated duplicate: the ACK got lost, the sender repeats its direct message (hop_start == hop_limit). Stock answers
 * it with a hop-0 ACK without want_ack, whatever hop limit the first ACK had (firmware 2.8.3
 * src/mesh/NextHopRouter.cpp:165-175, `sendAckNak(..., p->channel, 0)`; the same call at 2.7.26 NextHopRouter.cpp:67-75). */
static void test_duplicate_ack(void)
{
    fr_medium_init(&M, 1000);
    fr_node_t *a = fr_add_node(&M, &N[0], 0x5a00001c, 95, NULL);
    fr_node_t *b = fr_add_node(&M, &N[1], 0x5b000024, 96, NULL);
    keys_for(a, 8);
    keys_for(b, 9);
    fr_link(&M, a, b, 10);
    CHECK_EQ(mc_router_send_nodeinfo(&a->router, MC_BROADCAST, 0, true), MC_OK);
    fr_run(&M, 30000);

    /* a direct message of another port, so that B's first ACK is a plain one and has no retries of its own */
    meshtastic_Data d;
    memset(&d, 0, sizeof(d));
    d.portnum = meshtastic_PortNum_PRIVATE_APP;
    d.payload.size = 2;
    memcpy(d.payload.bytes, "hi", 2);
    M.tx_n = 0;
    M.link[1][0] = false; /* B hears A, but A does not hear B: the first ACK is lost */
    CHECK_EQ(mc_router_send(&a->router, b->router.cfg.node_num, 0, &d, true, NULL), MC_OK);
    while (M.tx_n < 2)
        fr_run(&M, 5);
    fr_run(&M, 1500); /* the ACK is on air and lost */
    M.link[1][0] = true; /* from now on the answer arrives */
    fr_run(&M, 120000);

    char ours[160];
    int acks_b = 0, first = -1, second = -1;
    for (int i = 0; i < M.tx_n; i++)
        if (M.tx_node[i] == 1 && M.tx_hdr[i].to == a->router.cfg.node_num) {
            if (acks_b++ == 0)
                first = i;
            else if (second < 0)
                second = i;
        }
    CHECK(first >= 0 && second >= 0);
    if (first < 0 || second < 0)
        return;
    snprintf(ours, sizeof(ours), "first ACK want_ack=%d hop_limit=%u", M.tx_hdr[first].want_ack, M.tx_hdr[first].hop_limit);
    kat("repeated duplicate: the first ACK uses the response hop limit", "first ACK want_ack=0 hop_limit=2", ours);
    snprintf(ours, sizeof(ours), "ch=0x%02x want_ack=%d hop_limit=%u hop_start=%u", M.tx_hdr[second].channel,
             M.tx_hdr[second].want_ack, M.tx_hdr[second].hop_limit, M.tx_hdr[second].hop_start);
    kat("repeated duplicate: the answer is a hop-0 ACK without want_ack (stock NextHopRouter.cpp:165-175)",
        "ch=0x08 want_ack=0 hop_limit=0 hop_start=0", ours);
    snprintf(ours, sizeof(ours), "ACKs from B=%d A delivered=%d pending A=%d", acks_b, a->ev_delivered, count_pending(a));
    kat("repeated duplicate: one answer, and A is told", "ACKs from B=2 A delivered=1 pending A=0", ours);
}

static void test_wipe(void)
{
    fr_medium_init(&M, 1000);
    fr_node_t *a = fr_add_node(&M, &N[0], 0x7b000001, 81, NULL);
    keys_for(a, 9);
    mc_nodes_get_or_add(&a->router.nodes, 0x1234, M.now);
    mc_router_wipe(&a->router);
    uint8_t zero[32] = {0};
    CHECK(!a->router.has_keys && memcmp(a->router.priv, zero, 32) == 0);
    CHECK_EQ(mc_nodes_count(&a->router.nodes), 0);
}

void suite_router(void)
{
    test_hop_limit();
    test_duplicates();
    test_implicit_ack_and_retries();
    test_pki_dm();
    test_budget();
    test_listen_before_talk();
    test_stock_frame();
    test_ack_wants_ack();
    test_duplicate_ack();
    test_wipe();
}
