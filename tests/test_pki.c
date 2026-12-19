/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 * Public-key direct messages both ways against the firmware (CryptoEngine::encryptCurve25519 and
 * regeneratePublicKey on the PC) and the stock PKI packet published in the firmware's unit test. */
#include "test_util.h"
#include "vectors/reference_vectors.h"

void suite_pki(void)
{
    char name[128];
    for (size_t i = 0; i < REF_PKI_COUNT; i++) {
        const ref_pki_t *v = &REF_PKI[i];
        uint8_t spriv[32], rpriv[32], spub[32], rpub[32], shared[32];
        hex2bin(i == 0 ? REF_X25519_PRIVATE_A : REF_X25519_PRIVATE_B, spriv, 32);
        hex2bin(i == 0 ? REF_X25519_PRIVATE_B : REF_X25519_PRIVATE_A, rpriv, 32);
        CHECK_EQ(mc_pki_public_key(&g_crypto, spriv, spub), MC_OK);
        CHECK_EQ(mc_pki_public_key(&g_crypto, rpriv, rpub), MC_OK);
        snprintf(name, sizeof(name), "PKI clamped private key %s", v->label);
        kat_hex(name, v->sender_private_clamped, spriv, 32);
        snprintf(name, sizeof(name), "PKI public key sender %s", v->label);
        kat_hex(name, v->sender_public, spub, 32);
        snprintf(name, sizeof(name), "PKI public key recipient %s", v->label);
        kat_hex(name, v->recipient_public, rpub, 32);
        CHECK_EQ(mc_pki_shared_key(&g_crypto, spriv, rpub, shared), MC_OK);
        snprintf(name, sizeof(name), "PKI shared key %s", v->label);
        kat_hex(name, v->shared_key, shared, 32);
        uint8_t blk[16];
        mc_nonce_block(v->from, v->id, v->extra_nonce, blk);
        snprintf(name, sizeof(name), "PKI nonce %s", v->label);
        kat_hex(name, v->nonce13, blk, 13);

        uint8_t plain[256], out[300], ref[300], back[300];
        size_t n = hex2bin(v->plain, plain, sizeof(plain));
        size_t rn = hex2bin(v->cipher, ref, sizeof(ref));
        size_t on = 0;
        CHECK_EQ(mc_pki_encrypt_with_nonce(&g_crypto, spriv, rpub, v->from, v->id, v->extra_nonce, plain, n, out,
                                           sizeof(out), &on),
                 MC_OK);
        snprintf(name, sizeof(name), "PKI encrypt %s", v->label);
        kat_hex(name, v->cipher, out, on);
        /* the recipient side: we decrypt the firmware's packet */
        CHECK_EQ(mc_pki_decrypt(&g_crypto, rpriv, spub, v->from, v->id, ref, rn, back, sizeof(back), &on), MC_OK);
        snprintf(name, sizeof(name), "PKI decrypt reference %s", v->label);
        kat_hex(name, v->plain, back, on);
        ref[3] ^= 0x80;
        CHECK_EQ(mc_pki_decrypt(&g_crypto, rpriv, spub, v->from, v->id, ref, rn, back, sizeof(back), &on), MC_ERR_AUTH);
        ref[3] ^= 0x80;
        CHECK_EQ(mc_pki_decrypt(&g_crypto, rpriv, spub, v->from + 1, v->id, ref, rn, back, sizeof(back), &on),
                 MC_ERR_AUTH);
    }

    /* The stock packet published in the firmware's test_crypto (test_PKC). */
    const ref_published_pki_t *p = &REF_PUBLISHED_PKI[0];
    uint8_t priv[32], spub[32], frame[128], shared[32], back[128];
    hex2bin(p->recipient_private, priv, 32);
    hex2bin(p->sender_public, spub, 32);
    size_t fn = hex2bin(p->frame, frame, sizeof(frame));
    mc_pki_clamp(priv);
    CHECK_EQ(mc_pki_shared_key(&g_crypto, priv, spub, shared), MC_OK);
    kat_hex("stock PKI packet: shared key (first 8 bytes)", p->shared_key_prefix, shared, 8);
    size_t on = 0;
    CHECK_EQ(mc_pki_decrypt(&g_crypto, priv, spub, p->from, p->id, frame + MC_HEADER_LEN, fn - MC_HEADER_LEN, back,
                            sizeof(back), &on),
             MC_OK);
    kat_hex("stock PKI packet: decrypt", p->plain, back, on);
    uint32_t extra = (uint32_t)frame[fn - 4] | ((uint32_t)frame[fn - 3] << 8) | ((uint32_t)frame[fn - 2] << 16) |
                     ((uint32_t)frame[fn - 1] << 24);
    uint8_t blk[16];
    mc_nonce_block(p->from, p->id, extra, blk);
    kat_hex("stock PKI packet: nonce", p->nonce13, blk, 13);
    meshtastic_Data d;
    CHECK_EQ(mc_data_decode(back, on, &d), MC_OK);
    CHECK_EQ(d.portnum, meshtastic_PortNum_TEXT_MESSAGE_APP);
    CHECK(d.payload.size == 4 && memcmp(d.payload.bytes, "test", 4) == 0);

    /* weak keys */
    uint8_t zero[32] = {0}, out[32];
    CHECK_EQ(mc_pki_shared_key(&g_crypto, priv, zero, out), MC_ERR_WEAK_KEY);
    uint8_t one[32] = {1}; /* small order: all-zero secret (or refused by the crypto library itself) */
    mc_status_t ws = mc_pki_shared_key(&g_crypto, priv, one, out);
    CHECK(ws == MC_ERR_WEAK_KEY || ws == MC_ERR_CRYPTO);
    CHECK_EQ(mc_pki_public_key(&g_crypto, zero, out), MC_ERR_WEAK_KEY);
    /* generated pairs agree on the shared key */
    uint8_t a[32], ap[32], b[32], bp[32], s1[32], s2[32];
    CHECK_EQ(mc_pki_generate(&g_crypto, &g_random_psa, a, ap), MC_OK);
    CHECK_EQ(mc_pki_generate(&g_crypto, &g_random_psa, b, bp), MC_OK);
    CHECK_EQ(mc_pki_shared_key(&g_crypto, a, bp, s1), MC_OK);
    CHECK_EQ(mc_pki_shared_key(&g_crypto, b, ap, s2), MC_OK);
    CHECK(memcmp(s1, s2, 32) == 0);
}
