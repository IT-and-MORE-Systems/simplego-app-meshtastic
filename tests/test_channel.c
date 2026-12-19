/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 * Channel keys, hashes and channel encryption against the firmware (Channels::getKey/hashFor,
 * CryptoEngine::encryptPacket and encryptPacketCCM run on the PC). */
#include "test_util.h"
#include "vectors/reference_vectors.h"

void suite_channel(void)
{
    char name[128];
    for (size_t i = 0; i < REF_CHANNEL_COUNT; i++) {
        const ref_channel_t *v = &REF_CHANNEL[i];
        uint8_t psk[32];
        size_t pl = hex2bin(v->psk, psk, sizeof(psk));
        mc_channel_t ch;
        CHECK_EQ(mc_channel_setup(&ch, v->name, psk, pl, v->aead != 0, "LongFast"), MC_OK);
        snprintf(name, sizeof(name), "channel key %s name='%s'%s", v->key_label, v->name, v->aead ? " aead" : "");
        if (!v->aead)
            kat_hex(name, v->expanded_key, ch.key, (size_t)ch.key_len);
        snprintf(name, sizeof(name), "channel hash %s name='%s'%s", v->key_label, v->name, v->aead ? " aead" : "");
        kat_u(name, v->hash, ch.hash);
    }

    for (size_t i = 0; i < REF_CHANNEL_CTR_COUNT; i++) {
        const ref_crypt_t *v = &REF_CHANNEL_CTR[i];
        uint8_t key[32], plain[256], ref_cipher[256], out[256], back[256];
        size_t kl = hex2bin(v->key, key, sizeof(key));
        size_t n = hex2bin(v->plain, plain, sizeof(plain));
        hex2bin(v->cipher, ref_cipher, sizeof(ref_cipher));
        mc_channel_t ch;
        CHECK_EQ(mc_channel_setup(&ch, "", key, kl, false, "LongFast"), MC_OK);
        size_t on = 0;
        CHECK_EQ(mc_channel_encrypt(&g_crypto, &ch, v->from, MC_BROADCAST, v->id, plain, n, out, sizeof(out), &on), MC_OK);
        snprintf(name, sizeof(name), "AES-CTR encrypt %s", v->label);
        kat_hex(name, v->cipher, out, on);
        CHECK_EQ(mc_channel_decrypt(&g_crypto, &ch, v->from, MC_BROADCAST, v->id, ref_cipher, n, back, sizeof(back), &on),
                 MC_OK);
        snprintf(name, sizeof(name), "AES-CTR decrypt reference %s", v->label);
        kat_hex(name, v->plain, back, on);
    }

    for (size_t i = 0; i < REF_CHANNEL_CCM_COUNT; i++) {
        const ref_ccm_t *v = &REF_CHANNEL_CCM[i];
        uint8_t key[32], plain[256], ref_cipher[300], out[300], back[300];
        size_t kl = hex2bin(v->key, key, sizeof(key));
        size_t n = hex2bin(v->plain, plain, sizeof(plain));
        size_t cn = hex2bin(v->cipher, ref_cipher, sizeof(ref_cipher));
        mc_channel_t ch;
        CHECK_EQ(mc_channel_setup(&ch, "", key, kl, true, "LongFast"), MC_OK);
        size_t on = 0;
        CHECK_EQ(mc_channel_encrypt(&g_crypto, &ch, v->from, v->to, v->id, plain, n, out, sizeof(out), &on), MC_OK);
        snprintf(name, sizeof(name), "AES-CCM channel encrypt %s", v->label);
        kat_hex(name, v->cipher, out, on);
        CHECK_EQ(mc_channel_decrypt(&g_crypto, &ch, v->from, v->to, v->id, ref_cipher, cn, back, sizeof(back), &on), MC_OK);
        snprintf(name, sizeof(name), "AES-CCM channel decrypt reference %s", v->label);
        kat_hex(name, v->plain, back, on);
        /* a flipped bit anywhere, or another `to`, fails authentication */
        ref_cipher[cn / 2] ^= 0x01;
        CHECK_EQ(mc_channel_decrypt(&g_crypto, &ch, v->from, v->to, v->id, ref_cipher, cn, back, sizeof(back), &on),
                 MC_ERR_AUTH);
        ref_cipher[cn / 2] ^= 0x01;
        CHECK_EQ(mc_channel_decrypt(&g_crypto, &ch, v->from, v->to ^ 1u, v->id, ref_cipher, cn, back, sizeof(back), &on),
                 MC_ERR_AUTH);
    }

    /* short forms: 0 = no encryption, n = default key with last byte + n - 1, short keys padded */
    uint8_t k[32];
    int8_t kl;
    uint8_t zero = 0, five = 5;
    mc_channel_expand_psk(&zero, 1, k, &kl);
    CHECK_EQ(kl, 0);
    mc_channel_expand_psk(&five, 1, k, &kl);
    CHECK_EQ(kl, 16);
    CHECK_EQ(k[15], 0x05);
    uint8_t three[3] = {1, 2, 3};
    mc_channel_expand_psk(three, 3, k, &kl);
    CHECK_EQ(kl, 16);
    CHECK_EQ(k[3], 0);
    uint8_t twenty[20] = {1};
    mc_channel_expand_psk(twenty, 20, k, &kl);
    CHECK_EQ(kl, 32);
    mc_channel_t ch;
    CHECK_EQ(mc_channel_setup(&ch, "Default", &zero, 1, true, "LongFast"), MC_OK);
    CHECK(ch.name[0] == 0 && !ch.aead); /* "Default" means "", AEAD needs a key */
    CHECK_EQ(mc_channel_setup(&ch, "TwelveChars!", NULL, 0, false, "LongFast"), MC_ERR_TOO_LARGE);
}
