/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo) */
#include "mc_crypto_psa.h"

#include <string.h>

static void aes_clear(void *ctx)
{
    mc_psa_ctx_t *c = (mc_psa_ctx_t *)ctx;
    if (c->aes_key != PSA_KEY_ID_NULL) {
        psa_destroy_key(c->aes_key);
        c->aes_key = PSA_KEY_ID_NULL;
    }
}

static int aes_set_key(void *ctx, const uint8_t *key, size_t key_len)
{
    mc_psa_ctx_t *c = (mc_psa_ctx_t *)ctx;
    aes_clear(ctx);
    psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&a, PSA_KEY_TYPE_AES);
    psa_set_key_bits(&a, (size_t)key_len * 8u);
    psa_set_key_usage_flags(&a, PSA_KEY_USAGE_ENCRYPT);
    psa_set_key_algorithm(&a, PSA_ALG_ECB_NO_PADDING);
    psa_status_t st = psa_import_key(&a, key, key_len, &c->aes_key);
    psa_reset_key_attributes(&a);
    return st == PSA_SUCCESS ? 0 : -1;
}

static int aes_encrypt_block(void *ctx, const uint8_t in[16], uint8_t out[16])
{
    mc_psa_ctx_t *c = (mc_psa_ctx_t *)ctx;
    uint8_t tmp[16];
    size_t n = 0;
    psa_status_t st = psa_cipher_encrypt(c->aes_key, PSA_ALG_ECB_NO_PADDING, in, 16, tmp, sizeof(tmp), &n);
    if (st != PSA_SUCCESS || n != 16)
        return -1;
    memcpy(out, tmp, 16); /* in and out may be the same block */
    return 0;
}

static int sha256(void *ctx, const uint8_t *data, size_t len, uint8_t out[32])
{
    (void)ctx;
    size_t n = 0;
    return psa_hash_compute(PSA_ALG_SHA_256, data, len, out, 32, &n) == PSA_SUCCESS && n == 32 ? 0 : -1;
}

static int x25519(void *ctx, uint8_t out[32], const uint8_t scalar[32], const uint8_t *point)
{
    (void)ctx;
    psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&a, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_MONTGOMERY));
    psa_set_key_bits(&a, 255);
    psa_set_key_usage_flags(&a, PSA_KEY_USAGE_DERIVE | PSA_KEY_USAGE_EXPORT);
    psa_set_key_algorithm(&a, PSA_ALG_ECDH);
    psa_key_id_t k = PSA_KEY_ID_NULL;
    psa_status_t st = psa_import_key(&a, scalar, 32, &k);
    psa_reset_key_attributes(&a);
    if (st != PSA_SUCCESS)
        return -1;
    size_t n = 0;
    if (point)
        st = psa_raw_key_agreement(PSA_ALG_ECDH, k, point, 32, out, 32, &n);
    else
        st = psa_export_public_key(k, out, 32, &n);
    psa_destroy_key(k);
    return st == PSA_SUCCESS && n == 32 ? 0 : -1;
}

static int random_fill(void *ctx, uint8_t *buf, size_t len)
{
    (void)ctx;
    return psa_generate_random(buf, len) == PSA_SUCCESS ? 0 : -1;
}

void mc_crypto_psa_init(mc_psa_ctx_t *ctx, mc_crypto_ops_t *crypto, mc_random_ops_t *rnd)
{
    ctx->aes_key = PSA_KEY_ID_NULL;
    if (crypto) {
        crypto->ctx = ctx;
        crypto->aes_set_key = aes_set_key;
        crypto->aes_encrypt_block = aes_encrypt_block;
        crypto->aes_clear = aes_clear;
        crypto->sha256 = sha256;
        crypto->x25519 = x25519;
    }
    if (rnd) {
        rnd->ctx = ctx;
        rnd->fill = random_fill;
    }
}
