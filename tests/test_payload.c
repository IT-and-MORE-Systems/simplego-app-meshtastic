/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 * Data payloads against the official meshtastic Python package's protobuf encoding.
 * The inputs are those of tools/reference/inputs.json. */
#include "test_util.h"
#include "vectors/reference_vectors.h"

static const ref_payload_t *find_payload(const char *label)
{
    for (size_t i = 0; i < REF_PAYLOAD_COUNT; i++)
        if (strcmp(REF_PAYLOAD[i].label, label) == 0)
            return &REF_PAYLOAD[i];
    return NULL;
}

static void check_encode(const char *label, meshtastic_Data *d)
{
    const ref_payload_t *v = find_payload(label);
    CHECK(v != NULL);
    if (!v)
        return;
    mc_data_mark_outgoing(d, false); /* bitfield present, as on every stock-originated packet */
    uint8_t out[256];
    size_t n = 0;
    CHECK_EQ(mc_data_encode(d, out, sizeof(out), &n), MC_OK);
    char name[96];
    const ref_payload_fw_t *fw = NULL;
    for (size_t i = 0; i < REF_PAYLOAD_FW_COUNT; i++)
        if (strcmp(REF_PAYLOAD_FW[i].label, label) == 0)
            fw = &REF_PAYLOAD_FW[i];
    CHECK(fw != NULL);
    if (fw) {
        snprintf(name, sizeof(name), "Data encode %s (firmware nanopb encoder)", label);
        kat_hex(name, fw->hex, out, n);
    }
    char ours_hex[600];
    bin2hex(out, n, ours_hex);
    snprintf(name, sizeof(name), "Data encode %s (meshtastic Python package)", label);
    if (strcmp(label, "nodeinfo") != 0) {
        kat(name, v->hex, ours_hex);
    } else {
        /* nanopb, like the firmware, writes the fixed 6 byte User.macaddr even when it is zero; the
         * Python package leaves it out. Compare the decoded User instead. */
        uint8_t pyb[256];
        size_t pn = hex2bin(v->hex, pyb, sizeof(pyb));
        meshtastic_Data pd;
        meshtastic_User pu, ou;
        bool same = mc_data_decode(pyb, pn, &pd) == MC_OK && mc_data_get_user(&pd, &pu) == MC_OK &&
                    mc_data_get_user(d, &ou) == MC_OK && strcmp(pu.id, ou.id) == 0 &&
                    strcmp(pu.long_name, ou.long_name) == 0 && strcmp(pu.short_name, ou.short_name) == 0 &&
                    pu.hw_model == ou.hw_model && pu.role == ou.role && pu.public_key.size == ou.public_key.size &&
                    memcmp(pu.public_key.bytes, ou.public_key.bytes, pu.public_key.size) == 0 &&
                    pd.want_response == d->want_response && pd.bitfield == d->bitfield;
        kat(name, "same fields", same ? "same fields" : "different");
    }

    uint8_t ref[256];
    size_t rn = hex2bin(v->hex, ref, sizeof(ref));
    meshtastic_Data back;
    CHECK_EQ(mc_data_decode(ref, rn, &back), MC_OK);
    CHECK_EQ(back.portnum, v->portnum);
    if (strcmp(label, "nodeinfo") != 0) {
        CHECK_EQ(back.payload.size, d->payload.size);
        CHECK(memcmp(back.payload.bytes, d->payload.bytes, d->payload.size) == 0);
    }
    CHECK_EQ(back.request_id, d->request_id);
    CHECK_EQ(back.reply_id, d->reply_id);
    CHECK_EQ(back.emoji, d->emoji);
    CHECK_EQ(back.want_response, d->want_response);
    CHECK(back.has_bitfield);
    CHECK_EQ(back.bitfield, v->bitfield);
}

void suite_payload(void)
{
    meshtastic_Data d;
    CHECK_EQ(mc_data_text(&d, "Hello mesh", 10), MC_OK);
    check_encode("text_short", &d);
    const char *longtext = "SimpleGo test message for the reference vectors. It is long enough to cross several AES "
                           "blocks and checks the counter.";
    CHECK_EQ(mc_data_text(&d, longtext, strlen(longtext)), MC_OK);
    check_encode("text_long", &d);

    CHECK_EQ(mc_data_reaction(&d, "\xF0\x9F\x91\x8D", 0x10406827u), MC_OK);
    CHECK(mc_data_is_reaction(&d));
    check_encode("reaction", &d);

    meshtastic_User u = meshtastic_User_init_zero;
    mc_user_id_for(REF_NODE_A, u.id);
    strcpy(u.long_name, "SimpleGo Test A");
    strcpy(u.short_name, "SGA");
    u.hw_model = meshtastic_HardwareModel_PRIVATE_HW;
    u.role = meshtastic_Config_DeviceConfig_Role_CLIENT;
    u.public_key.size = 32;
    hex2bin(REF_PKI[0].sender_public, u.public_key.bytes, 32);
    CHECK_EQ(mc_data_nodeinfo(&d, &u, true), MC_OK);
    check_encode("nodeinfo", &d);
    meshtastic_User u2;
    CHECK_EQ(mc_data_get_user(&d, &u2), MC_OK);
    CHECK(strcmp(u2.id, "!08e3132b") == 0 && strcmp(u2.short_name, "SGA") == 0 && u2.public_key.size == 32);

    CHECK_EQ(mc_data_routing(&d, meshtastic_Routing_Error_NONE, 0xcaec86a5u), MC_OK);
    check_encode("ack", &d);
    meshtastic_Routing r;
    CHECK_EQ(mc_data_get_routing(&d, &r), MC_OK);
    CHECK_EQ(r.which_variant, meshtastic_Routing_error_reason_tag);
    CHECK_EQ(r.error_reason, meshtastic_Routing_Error_NONE);
    CHECK_EQ(mc_data_routing(&d, meshtastic_Routing_Error_NO_CHANNEL, 0x623efe11u), MC_OK);
    check_encode("nak_no_channel", &d);

    /* portnum 0 counts as a wrong key; garbage does not decode */
    uint8_t zero_port[] = {0x08, 0x00, 0x12, 0x01, 0x41};
    CHECK_EQ(mc_data_decode(zero_port, sizeof(zero_port), &d), MC_ERR_DECODE);
    uint8_t junk[] = {0xff, 0xff, 0xff, 0xff};
    CHECK_EQ(mc_data_decode(junk, sizeof(junk), &d), MC_ERR_DECODE);
    char big[300];
    memset(big, 'x', sizeof(big));
    CHECK_EQ(mc_data_text(&d, big, 234), MC_ERR_TOO_LARGE);
    CHECK_EQ(mc_data_text(&d, big, 233), MC_OK);
}
