/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * mesh_core: AES modes built on the injected AES block function.
 *   CTR: 16 byte initial block, 32 bit big-endian counter in its last four bytes.
 *   CCM: RFC 3610 / NIST SP 800-38C with L = 2 (13 byte nonce) and a tag of M bytes.
 */
#ifndef MESH_CORE_MC_AES_H
#define MESH_CORE_MC_AES_H

#include "mc_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MC_CCM_NONCE_LEN 13u

/* In place. The counter in iv[12..15] counts up per block. */
mc_status_t mc_aes_ctr(const mc_crypto_ops_t *c, const uint8_t *key, size_t key_len, const uint8_t iv[16], uint8_t *buf,
                       size_t len);

/* out gets len bytes of ciphertext, tag gets tag_len (4..16, even) bytes. aad may be NULL. */
mc_status_t mc_aes_ccm_encrypt(const mc_crypto_ops_t *c, const uint8_t *key, size_t key_len,
                               const uint8_t nonce[MC_CCM_NONCE_LEN], size_t tag_len, const uint8_t *aad, size_t aad_len,
                               const uint8_t *plain, size_t len, uint8_t *out, uint8_t *tag);

/* Returns MC_ERR_AUTH and wipes `out` when the tag does not verify. */
mc_status_t mc_aes_ccm_decrypt(const mc_crypto_ops_t *c, const uint8_t *key, size_t key_len,
                               const uint8_t nonce[MC_CCM_NONCE_LEN], size_t tag_len, const uint8_t *aad, size_t aad_len,
                               const uint8_t *cipher, size_t len, const uint8_t *tag, uint8_t *out);

#ifdef __cplusplus
}
#endif

#endif
