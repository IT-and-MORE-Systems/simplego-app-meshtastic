/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * mesh_core: the injected platform services. mesh_core has no crypto, clock, random source or radio
 * of its own; the host passes these small tables in. ports/psa provides the crypto table on top of
 * the PSA Crypto API (mbedTLS on the PC, ESP-IDF on the P4).
 */
#ifndef MESH_CORE_MC_PLATFORM_H
#define MESH_CORE_MC_PLATFORM_H

#include "mc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Block cipher, hash and X25519. Every function returns 0 on success. */
typedef struct mc_crypto_ops {
    void *ctx;
    /* Load an AES key (16 or 32 bytes) for the following aes_encrypt_block calls. */
    int (*aes_set_key)(void *ctx, const uint8_t *key, size_t key_len);
    /* One AES block (ECB, encrypt direction only: CTR and CCM never decrypt a block). */
    int (*aes_encrypt_block)(void *ctx, const uint8_t in[16], uint8_t out[16]);
    /* Wipe the loaded key. */
    void (*aes_clear)(void *ctx);
    int (*sha256)(void *ctx, const uint8_t *data, size_t len, uint8_t out[32]);
    /* X25519 (RFC 7748): out = scalar * point. point == NULL means the base point (public key). */
    int (*x25519)(void *ctx, uint8_t out[32], const uint8_t scalar[32], const uint8_t *point);
} mc_crypto_ops_t;

/* Cryptographically strong random bytes. Returns 0 on success. */
typedef struct mc_random_ops {
    void *ctx;
    int (*fill)(void *ctx, uint8_t *buf, size_t len);
} mc_random_ops_t;

/* Monotonic clock in milliseconds (wraps after 49.7 days; mesh_core uses wrap-safe differences). */
typedef struct mc_clock_ops {
    void *ctx;
    uint32_t (*now_ms)(void *ctx);
} mc_clock_ops_t;

typedef struct mc_platform {
    const mc_crypto_ops_t *crypto;
    const mc_random_ops_t *random;
    const mc_clock_ops_t *clock;
} mc_platform_t;

/* Uniform random value in [lo, hi) from the injected source (lo when hi <= lo). */
uint32_t mc_random_range(const mc_random_ops_t *rnd, uint32_t lo, uint32_t hi);

/* Wipe memory in a way the compiler keeps. */
void mc_wipe(void *p, size_t n);

#ifdef __cplusplus
}
#endif

#endif
