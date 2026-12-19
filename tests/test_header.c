/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 * Header encode/decode against the firmware's encodeRadioBuffer and receive-side decode. */
#include "test_util.h"
#include "vectors/reference_vectors.h"

void suite_header(void)
{
    for (size_t i = 0; i < REF_HEADER_COUNT; i++) {
        const ref_header_t *v = &REF_HEADER[i];
        mc_header_t h;
        memset(&h, 0, sizeof(h));
        h.from = v->from;
        h.to = v->to;
        h.id = v->id;
        h.channel = (uint8_t)v->channel;
        h.next_hop = (uint8_t)v->next_hop;
        h.relay_node = (uint8_t)v->relay_node;
        h.hop_limit = (uint8_t)v->hop_limit;
        h.hop_start = (uint8_t)v->hop_start;
        h.want_ack = v->want_ack != 0;
        h.via_mqtt = v->via_mqtt != 0;
        const uint8_t payload[4] = {0xde, 0xad, 0xbe, 0xef};
        uint8_t frame[64];
        int n = mc_frame_build(&h, payload, sizeof(payload), frame, sizeof(frame));
        char name[96];
        snprintf(name, sizeof(name), "header encode %s", v->label);
        CHECK_EQ(n, 20);
        kat_hex(name, v->frame, frame, (size_t)n);

        uint8_t ref[64];
        size_t rn = hex2bin(v->frame, ref, sizeof(ref));
        mc_header_t d;
        CHECK_EQ(mc_header_decode(ref, rn, &d), MC_OK);
        char exp[160], ours[160];
        snprintf(exp, sizeof(exp), "to=%08x from=%08x id=%08x hl=%u hs=%u ack=%u mqtt=%u ch=%u nh=%u rn=%u", v->to, v->from,
                 v->id, v->hop_limit, v->hop_start, v->want_ack, v->via_mqtt, v->channel, v->dec_next_hop,
                 v->dec_relay_node);
        snprintf(ours, sizeof(ours), "to=%08x from=%08x id=%08x hl=%u hs=%u ack=%u mqtt=%u ch=%u nh=%u rn=%u", d.to, d.from,
                 d.id, d.hop_limit, d.hop_start, d.want_ack, d.via_mqtt, d.channel, d.next_hop, d.relay_node);
        snprintf(name, sizeof(name), "header decode %s", v->label);
        kat(name, exp, ours);
    }

    /* The stock PKI packet from the firmware's unit test: parse its header. */
    const ref_published_pki_t *p = &REF_PUBLISHED_PKI[0];
    uint8_t f[128];
    size_t fn = hex2bin(p->frame, f, sizeof(f));
    mc_header_t h;
    CHECK_EQ(mc_header_decode(f, fn, &h), MC_OK);
    char ours[96];
    snprintf(ours, sizeof(ours), "from=%08x id=%08x ch=%u hl=%u hs=%u ack=%u", h.from, h.id, h.channel, h.hop_limit,
             h.hop_start, h.want_ack);
    char exp[96];
    snprintf(exp, sizeof(exp), "from=%08x id=%08x ch=0 hl=3 hs=3 ack=1", p->from, p->id);
    kat("header decode stock PKI frame (firmware test_PKC)", exp, ours);
    CHECK_EQ(h.to, 0x7a6d648cu);

    /* edge cases */
    CHECK_EQ(mc_header_decode(f, 15, &h), MC_ERR_SHORT);
    uint8_t z[16] = {0};
    CHECK_EQ(mc_header_decode(z, sizeof(z), &h), MC_ERR_NO_SENDER);
    mc_header_t big = {1, 2, 3, 9, 3, false, false, 0, 0, 0};
    uint8_t out[16];
    mc_header_encode(&big, out);
    CHECK_EQ(out[12] & 7, 3); /* hop limit above 7 goes out as 3, as stock */
}
