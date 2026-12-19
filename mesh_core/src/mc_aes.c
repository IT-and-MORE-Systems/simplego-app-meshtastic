/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * AES-CTR and AES-CCM from their specifications (NIST SP 800-38A section 6.5, RFC 3610), on top of
 * the injected single-block AES. */
#include "mesh_core/mc_aes.h"

#include <string.h>

static int set_key(const mc_crypto_ops_t *c, const uint8_t *key, size_t key_len)
{
    if (!c || !c->aes_set_key || !c->aes_encrypt_block || !key || (key_len != 16 && key_len != 32))
        return -1;
    return c->aes_set_key(c->ctx, key, key_len);
}

static void clear_key(const mc_crypto_ops_t *c)
{
    if (c->aes_clear)
        c->aes_clear(c->ctx);
}

mc_status_t mc_aes_ctr(const mc_crypto_ops_t *c, const uint8_t *key, size_t key_len, const uint8_t iv[16], uint8_t *buf,
                       size_t len)
{
    if (len && !buf)
        return MC_ERR_ARG;
    if (set_key(c, key, key_len) != 0)
        return MC_ERR_CRYPTO;
    uint8_t ctr[16], ks[16];
    memcpy(ctr, iv, 16);
    mc_status_t st = MC_OK;
    for (size_t off = 0; off < len; off += 16) {
        if (c->aes_encrypt_block(c->ctx, ctr, ks) != 0) {
            st = MC_ERR_CRYPTO;
            break;
        }
        size_t n = len - off < 16 ? len - off : 16;
        for (size_t i = 0; i < n; i++)
            buf[off + i] ^= ks[i];
        for (int i = 15; i >= 12; i--) /* 32 bit counter, big endian */
            if (++ctr[i] != 0)
                break;
    }
    mc_wipe(ks, sizeof(ks));
    clear_key(c);
    return st;
}

/* ---- CCM, L = 2 ---- */

static int ccm_check(size_t tag_len, size_t aad_len, size_t len)
{
    if (tag_len < 4 || tag_len > 16 || (tag_len & 1))
        return -1;
    if (len > 0xFFFF || aad_len >= 0xFF00)
        return -1;
    return 0;
}

static void xor_block(uint8_t *x, const uint8_t *y, size_t n)
{
    for (size_t i = 0; i < n; i++)
        x[i] ^= y[i];
}

/* CBC-MAC over B0, the encoded AAD and the plaintext. */
static int ccm_mac(const mc_crypto_ops_t *c, const uint8_t *nonce, size_t tag_len, const uint8_t *aad, size_t aad_len,
                   const uint8_t *plain, size_t len, uint8_t x[16])
{
    uint8_t b[16];
    b[0] = (uint8_t)((aad_len ? 0x40 : 0) | (((tag_len - 2) / 2) << 3) | (2 - 1));
    memcpy(b + 1, nonce, MC_CCM_NONCE_LEN);
    b[14] = (uint8_t)(len >> 8);
    b[15] = (uint8_t)len;
    if (c->aes_encrypt_block(c->ctx, b, x) != 0)
        return -1;
    if (aad_len) {
        /* 2 byte length prefix (aad_len < 0xFF00), then the AAD, zero padded to whole blocks */
        uint8_t blk[16];
        size_t pos = 0, used = 2;
        memset(blk, 0, sizeof(blk));
        blk[0] = (uint8_t)(aad_len >> 8);
        blk[1] = (uint8_t)aad_len;
        for (;;) {
            size_t n = 16 - used;
            if (n > aad_len - pos)
                n = aad_len - pos;
            memcpy(blk + used, aad + pos, n);
            pos += n;
            used += n;
            if (used == 16 || pos == aad_len) {
                xor_block(x, blk, 16);
                if (c->aes_encrypt_block(c->ctx, x, x) != 0)
                    return -1;
                memset(blk, 0, sizeof(blk));
                used = 0;
                if (pos == aad_len)
                    break;
            }
        }
    }
    for (size_t off = 0; off < len; off += 16) {
        size_t n = len - off < 16 ? len - off : 16;
        xor_block(x, plain + off, n);
        if (c->aes_encrypt_block(c->ctx, x, x) != 0)
            return -1;
    }
    return 0;
}

/* CTR part: A_i = flags(L-1) | nonce | counter i (16 bit). S_0 masks the tag, S_1.. the data. */
static int ccm_ctr(const mc_crypto_ops_t *c, const uint8_t *nonce, const uint8_t *in, size_t len, uint8_t *out,
                   uint8_t s0[16])
{
    uint8_t a[16], s[16];
    a[0] = 2 - 1;
    memcpy(a + 1, nonce, MC_CCM_NONCE_LEN);
    a[14] = 0;
    a[15] = 0;
    if (c->aes_encrypt_block(c->ctx, a, s0) != 0)
        return -1;
    uint16_t i = 1;
    for (size_t off = 0; off < len; off += 16, i++) {
        a[14] = (uint8_t)(i >> 8);
        a[15] = (uint8_t)i;
        if (c->aes_encrypt_block(c->ctx, a, s) != 0)
            return -1;
        size_t n = len - off < 16 ? len - off : 16;
        for (size_t k = 0; k < n; k++)
            out[off + k] = in[off + k] ^ s[k];
    }
    mc_wipe(s, sizeof(s));
    return 0;
}

mc_status_t mc_aes_ccm_encrypt(const mc_crypto_ops_t *c, const uint8_t *key, size_t key_len,
                               const uint8_t nonce[MC_CCM_NONCE_LEN], size_t tag_len, const uint8_t *aad, size_t aad_len,
                               const uint8_t *plain, size_t len, uint8_t *out, uint8_t *tag)
{
    if (!nonce || !tag || (len && (!plain || !out)) || (aad_len && !aad) || ccm_check(tag_len, aad_len, len) != 0)
        return MC_ERR_ARG;
    if (set_key(c, key, key_len) != 0)
        return MC_ERR_CRYPTO;
    uint8_t x[16], s0[16];
    mc_status_t st = MC_OK;
    if (ccm_mac(c, nonce, tag_len, aad, aad_len, plain, len, x) != 0 || ccm_ctr(c, nonce, plain, len, out, s0) != 0)
        st = MC_ERR_CRYPTO;
    else
        for (size_t i = 0; i < tag_len; i++)
            tag[i] = x[i] ^ s0[i];
    mc_wipe(x, sizeof(x));
    mc_wipe(s0, sizeof(s0));
    clear_key(c);
    return st;
}

mc_status_t mc_aes_ccm_decrypt(const mc_crypto_ops_t *c, const uint8_t *key, size_t key_len,
                               const uint8_t nonce[MC_CCM_NONCE_LEN], size_t tag_len, const uint8_t *aad, size_t aad_len,
                               const uint8_t *cipher, size_t len, const uint8_t *tag, uint8_t *out)
{
    if (!nonce || !tag || (len && (!cipher || !out)) || (aad_len && !aad) || ccm_check(tag_len, aad_len, len) != 0)
        return MC_ERR_ARG;
    if (set_key(c, key, key_len) != 0)
        return MC_ERR_CRYPTO;
    uint8_t x[16], s0[16];
    mc_status_t st = MC_OK;
    if (ccm_ctr(c, nonce, cipher, len, out, s0) != 0 || ccm_mac(c, nonce, tag_len, aad, aad_len, out, len, x) != 0) {
        st = MC_ERR_CRYPTO;
    } else {
        uint8_t diff = 0;
        for (size_t i = 0; i < tag_len; i++)
            diff |= (uint8_t)((x[i] ^ s0[i]) ^ tag[i]);
        if (diff != 0)
            st = MC_ERR_AUTH;
    }
    if (st != MC_OK && len)
        mc_wipe(out, len);
    mc_wipe(x, sizeof(x));
    mc_wipe(s0, sizeof(s0));
    clear_key(c);
    return st;
}
