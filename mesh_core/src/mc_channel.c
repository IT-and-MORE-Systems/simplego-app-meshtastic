/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo) */
#include "mesh_core/mc_channel.h"

#include <string.h>

#include "mesh_core/mc_aes.h"

/* Published Meshtastic default channel key (documented in the Meshtastic encryption docs). */
const uint8_t mc_default_psk[16] = {0xd4, 0xf1, 0xbb, 0x3a, 0x20, 0x29, 0x07, 0x59,
                                    0xf0, 0xbc, 0xff, 0xab, 0xcf, 0x4e, 0x69, 0x01};

uint8_t mc_xor_hash(const uint8_t *p, size_t len)
{
    uint8_t h = 0;
    for (size_t i = 0; i < len; i++)
        h ^= p[i];
    return h;
}

void mc_channel_expand_psk(const uint8_t *psk, size_t psk_len, uint8_t key[32], int8_t *key_len)
{
    memset(key, 0, 32);
    if (psk_len > 32 || (psk_len && !psk)) {
        *key_len = -1;
        return;
    }
    if (psk_len == 0) {
        *key_len = 0;
        return;
    }
    if (psk_len == 1) {
        if (psk[0] == 0) {
            *key_len = 0;
            return;
        }
        memcpy(key, mc_default_psk, sizeof(mc_default_psk));
        key[15] = (uint8_t)(key[15] + psk[0] - 1);
        *key_len = 16;
        return;
    }
    memcpy(key, psk, psk_len);
    *key_len = psk_len <= 16 ? 16 : 32;
}

int mc_channel_hash(const char *effective_name, const uint8_t *key, int8_t key_len, bool aead)
{
    if (key_len < 0)
        return -1;
    uint8_t h = mc_xor_hash((const uint8_t *)effective_name, strlen(effective_name));
    h ^= mc_xor_hash(key, (size_t)key_len);
    if (aead)
        h ^= MC_AEAD_HASH_XOR;
    return h;
}

mc_status_t mc_channel_setup(mc_channel_t *ch, const char *name, const uint8_t *psk, size_t psk_len, bool aead,
                             const char *preset_name)
{
    if (!ch || !preset_name)
        return MC_ERR_ARG;
    memset(ch, 0, sizeof(*ch));
    if (name) {
        if (strlen(name) > MC_CHANNEL_NAME_MAX)
            return MC_ERR_TOO_LARGE;
        if (strcmp(name, "Default") != 0)
            strcpy(ch->name, name);
    }
    mc_channel_expand_psk(psk, psk_len, ch->key, &ch->key_len);
    if (ch->key_len < 0)
        return MC_ERR_ARG;
    ch->aead = aead && ch->key_len > 0;
    const char *eff = ch->name[0] ? ch->name : preset_name;
    ch->hash = (uint8_t)mc_channel_hash(eff, ch->key, ch->key_len, ch->aead);
    return MC_OK;
}

mc_status_t mc_channel_setup_default(mc_channel_t *ch, const char *preset_name)
{
    static const uint8_t one = 1;
    return mc_channel_setup(ch, "", &one, 1, false, preset_name);
}

void mc_nonce_block(mc_node_num_t from, mc_packet_id_t id, uint32_t extra, uint8_t out[16])
{
    memset(out, 0, 16);
    for (int i = 0; i < 4; i++) {
        out[i] = (uint8_t)(id >> (8 * i)); /* id as u64 LE: bytes 4..7 stay 0 */
        out[8 + i] = (uint8_t)(from >> (8 * i));
    }
    if (extra)
        for (int i = 0; i < 4; i++)
            out[4 + i] = (uint8_t)(extra >> (8 * i));
}

static void aad_for(mc_node_num_t from, mc_node_num_t to, uint8_t aad[8])
{
    for (int i = 0; i < 4; i++) {
        aad[i] = (uint8_t)(from >> (8 * i));
        aad[4 + i] = (uint8_t)(to >> (8 * i));
    }
}

mc_status_t mc_channel_encrypt(const mc_crypto_ops_t *c, const mc_channel_t *ch, mc_node_num_t from, mc_node_num_t to,
                               mc_packet_id_t id, const uint8_t *plain, size_t len, uint8_t *out, size_t out_cap,
                               size_t *out_len)
{
    if (!ch || !out || !out_len || (len && !plain) || ch->key_len < 0)
        return MC_ERR_ARG;
    uint8_t blk[16];
    mc_nonce_block(from, id, 0, blk);
    if (ch->aead) {
        if (out_cap < len + MC_AEAD_TAG_LEN)
            return MC_ERR_SHORT;
        uint8_t aad[8];
        aad_for(from, to, aad);
        mc_status_t st = mc_aes_ccm_encrypt(c, ch->key, (size_t)ch->key_len, blk, MC_AEAD_TAG_LEN, aad, sizeof(aad), plain,
                                            len, out, out + len);
        if (st == MC_OK)
            *out_len = len + MC_AEAD_TAG_LEN;
        return st;
    }
    if (out_cap < len)
        return MC_ERR_SHORT;
    if (len)
        memmove(out, plain, len);
    *out_len = len;
    if (ch->key_len == 0)
        return MC_OK; /* encryption switched off on this channel */
    return mc_aes_ctr(c, ch->key, (size_t)ch->key_len, blk, out, len);
}

mc_status_t mc_channel_decrypt(const mc_crypto_ops_t *c, const mc_channel_t *ch, mc_node_num_t from, mc_node_num_t to,
                               mc_packet_id_t id, const uint8_t *in, size_t len, uint8_t *out, size_t out_cap,
                               size_t *out_len)
{
    if (!ch || !out || !out_len || (len && !in) || ch->key_len < 0)
        return MC_ERR_ARG;
    uint8_t blk[16];
    mc_nonce_block(from, id, 0, blk);
    if (ch->aead) {
        if (len <= MC_AEAD_TAG_LEN)
            return MC_ERR_SHORT;
        size_t n = len - MC_AEAD_TAG_LEN;
        if (out_cap < n)
            return MC_ERR_SHORT;
        uint8_t aad[8];
        aad_for(from, to, aad);
        mc_status_t st =
            mc_aes_ccm_decrypt(c, ch->key, (size_t)ch->key_len, blk, MC_AEAD_TAG_LEN, aad, sizeof(aad), in, n, in + n, out);
        if (st == MC_OK)
            *out_len = n;
        return st;
    }
    if (out_cap < len)
        return MC_ERR_SHORT;
    if (len)
        memmove(out, in, len);
    *out_len = len;
    if (ch->key_len == 0)
        return MC_OK;
    return mc_aes_ctr(c, ch->key, (size_t)ch->key_len, blk, out, len);
}
