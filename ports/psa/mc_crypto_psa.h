/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * mesh_core crypto and random on the PSA Crypto API (Mbed TLS 3.6 on the PC; ESP-IDF's PSA on the
 * P4 later). psa_crypto_init() must have run.
 */
#ifndef MC_CRYPTO_PSA_H
#define MC_CRYPTO_PSA_H

#include <psa/crypto.h>

#include "mesh_core/mc_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mc_psa_ctx {
    psa_key_id_t aes_key;
} mc_psa_ctx_t;

/* Fills both tables; they keep a pointer to ctx. */
void mc_crypto_psa_init(mc_psa_ctx_t *ctx, mc_crypto_ops_t *crypto, mc_random_ops_t *rnd);

#ifdef __cplusplus
}
#endif

#endif
