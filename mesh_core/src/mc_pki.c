/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo) */
#include "mesh_core/mc_pki.h"

#include <string.h>

#include "mesh_core/mc_aes.h"
#include "mesh_core/mc_channel.h"

static bool all_zero(const uint8_t *p, size_t n)
{
    uint8_t acc = 0;
    for (size_t i = 0; i < n; i++)
        acc |= p[i];
    return acc == 0;
}

void mc_pki_clamp(uint8_t priv[32])
{
    priv[0] &= 0xF8;
    priv[31] = (uint8_t)((priv[31] & 0x7F) | 0x40);
}

mc_status_t mc_pki_public_key(const mc_crypto_ops_t *c, uint8_t priv[32], uint8_t pub[32])
{
    if (!c || !c->x25519 || !priv || !pub)
        return MC_ERR_ARG;
    if (all_zero(priv, 32))
        return MC_ERR_WEAK_KEY;
    mc_pki_clamp(priv);
    if (c->x25519(c->ctx, pub, priv, NULL) != 0)
        return MC_ERR_CRYPTO;
    if (all_zero(pub, 32))
        return MC_ERR_WEAK_KEY;
    return MC_OK;
}

mc_status_t mc_pki_generate(const mc_crypto_ops_t *c, const mc_random_ops_t *rnd, uint8_t priv[32], uint8_t pub[32])
{
    if (!rnd || !rnd->fill)
        return MC_ERR_ARG;
    if (rnd->fill(rnd->ctx, priv, 32) != 0)
        return MC_ERR_CRYPTO;
    mc_status_t st = mc_pki_public_key(c, priv, pub);
    if (st != MC_OK)
        mc_wipe(priv, 32);
    return st;
}

mc_status_t mc_pki_shared_key(const mc_crypto_ops_t *c, const uint8_t priv[32], const uint8_t peer_pub[32],
                              uint8_t out[32])
{
    if (!c || !c->x25519 || !c->sha256 || !priv || !peer_pub || !out)
        return MC_ERR_ARG;
    if (all_zero(peer_pub, 32))
        return MC_ERR_WEAK_KEY;
    uint8_t s[32];
    if (c->x25519(c->ctx, s, priv, peer_pub) != 0) {
        mc_wipe(s, sizeof(s));
        return MC_ERR_CRYPTO;
    }
    if (all_zero(s, sizeof(s))) /* small-order peer key: no contribution from our secret */
        return MC_ERR_WEAK_KEY;
    int r = c->sha256(c->ctx, s, sizeof(s), out);
    mc_wipe(s, sizeof(s));
    return r == 0 ? MC_OK : MC_ERR_CRYPTO;
}

mc_status_t mc_pki_encrypt_with_nonce(const mc_crypto_ops_t *c, const uint8_t priv[32], const uint8_t peer_pub[32],
                                      mc_node_num_t from, mc_packet_id_t id, uint32_t extra_nonce, const uint8_t *plain,
                                      size_t len, uint8_t *out, size_t out_cap, size_t *out_len)
{
    if (!out || !out_len || (len && !plain))
        return MC_ERR_ARG;
    if (out_cap < len + MC_PKC_OVERHEAD)
        return MC_ERR_SHORT;
    uint8_t key[32], blk[16];
    mc_status_t st = mc_pki_shared_key(c, priv, peer_pub, key);
    if (st != MC_OK)
        return st;
    mc_nonce_block(from, id, extra_nonce, blk);
    st = mc_aes_ccm_encrypt(c, key, sizeof(key), blk, MC_PKC_TAG_LEN, NULL, 0, plain, len, out, out + len);
    mc_wipe(key, sizeof(key));
    if (st != MC_OK)
        return st;
    for (int i = 0; i < 4; i++)
        out[len + MC_PKC_TAG_LEN + i] = (uint8_t)(extra_nonce >> (8 * i));
    *out_len = len + MC_PKC_OVERHEAD;
    return MC_OK;
}

mc_status_t mc_pki_encrypt(const mc_crypto_ops_t *c, const mc_random_ops_t *rnd, const uint8_t priv[32],
                           const uint8_t peer_pub[32], mc_node_num_t from, mc_packet_id_t id, const uint8_t *plain,
                           size_t len, uint8_t *out, size_t out_cap, size_t *out_len)
{
    uint8_t b[4];
    if (!rnd || !rnd->fill || rnd->fill(rnd->ctx, b, sizeof(b)) != 0)
        return MC_ERR_CRYPTO;
    uint32_t extra = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
    return mc_pki_encrypt_with_nonce(c, priv, peer_pub, from, id, extra, plain, len, out, out_cap, out_len);
}

mc_status_t mc_pki_decrypt(const mc_crypto_ops_t *c, const uint8_t priv[32], const uint8_t peer_pub[32],
                           mc_node_num_t from, mc_packet_id_t id, const uint8_t *in, size_t len, uint8_t *out,
                           size_t out_cap, size_t *out_len)
{
    if (!in || !out || !out_len)
        return MC_ERR_ARG;
    if (len <= MC_PKC_OVERHEAD)
        return MC_ERR_SHORT;
    size_t n = len - MC_PKC_OVERHEAD;
    if (out_cap < n)
        return MC_ERR_SHORT;
    const uint8_t *tag = in + n;
    const uint8_t *en = tag + MC_PKC_TAG_LEN;
    uint32_t extra = (uint32_t)en[0] | ((uint32_t)en[1] << 8) | ((uint32_t)en[2] << 16) | ((uint32_t)en[3] << 24);
    uint8_t key[32], blk[16];
    mc_status_t st = mc_pki_shared_key(c, priv, peer_pub, key);
    if (st != MC_OK)
        return st;
    mc_nonce_block(from, id, extra, blk);
    st = mc_aes_ccm_decrypt(c, key, sizeof(key), blk, MC_PKC_TAG_LEN, NULL, 0, in, n, tag, out);
    mc_wipe(key, sizeof(key));
    if (st == MC_OK)
        *out_len = n;
    return st;
}
