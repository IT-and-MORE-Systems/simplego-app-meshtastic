/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 * Minimal test helpers. Every known-answer check also prints a TABLE line (test | expected | ours |
 * result) that tools/test_table.py turns into the report table. */
#ifndef TEST_UTIL_H
#define TEST_UTIL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "mesh_core/mesh_core.h"

extern int g_checks;
extern int g_failures;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        g_checks++;                                                                                                    \
        if (!(cond)) {                                                                                                 \
            g_failures++;                                                                                              \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                   \
        }                                                                                                              \
    } while (0)

#define CHECK_EQ(a, b)                                                                                                 \
    do {                                                                                                               \
        long long _a = (long long)(a), _b = (long long)(b);                                                            \
        g_checks++;                                                                                                    \
        if (_a != _b) {                                                                                                \
            g_failures++;                                                                                              \
            printf("  FAIL %s:%d: %s == %s (%lld != %lld)\n", __FILE__, __LINE__, #a, #b, _a, _b);                      \
        }                                                                                                              \
    } while (0)

size_t hex2bin(const char *hex, uint8_t *out, size_t cap);
void bin2hex(const uint8_t *b, size_t n, char *out); /* out holds 2n+1 */

/* Known-answer row: prints TABLE|name|expected|ours|PASS/FAIL and counts it. Returns pass. */
bool kat(const char *name, const char *expected, const char *ours);
bool kat_u(const char *name, unsigned long long expected, unsigned long long ours);
bool kat_hex(const char *name, const char *expected_hex, const uint8_t *ours, size_t n);

/* PSA crypto for everything, and a seeded, repeatable non-crypto random source for simulations. */
extern mc_crypto_ops_t g_crypto;
extern mc_random_ops_t g_random_psa;
void test_platform_init(void);

typedef struct test_prng {
    uint64_t s;
} test_prng_t;
void test_prng_ops(test_prng_t *p, uint64_t seed, mc_random_ops_t *ops);

void suite_header(void);
void suite_channel(void);
void suite_pki(void);
void suite_payload(void);
void suite_region(void);
void suite_airtime(void);
void suite_router(void);

#endif
