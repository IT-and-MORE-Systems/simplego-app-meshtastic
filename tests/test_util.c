/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo) */
#include "test_util.h"

#include <stdlib.h>

#include "mc_crypto_psa.h"

int g_checks;
int g_failures;

mc_crypto_ops_t g_crypto;
mc_random_ops_t g_random_psa;
static mc_psa_ctx_t g_psa;

size_t hex2bin(const char *hex, uint8_t *out, size_t cap)
{
    size_t n = strlen(hex) / 2;
    if (n > cap)
        n = cap;
    for (size_t i = 0; i < n; i++) {
        unsigned v = 0;
        sscanf(hex + 2 * i, "%2x", &v);
        out[i] = (uint8_t)v;
    }
    return n;
}

void bin2hex(const uint8_t *b, size_t n, char *out)
{
    static const char d[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[2 * i] = d[b[i] >> 4];
        out[2 * i + 1] = d[b[i] & 15];
    }
    out[2 * n] = 0;
}

bool kat(const char *name, const char *expected, const char *ours)
{
    bool pass = strcmp(expected, ours) == 0;
    g_checks++;
    if (!pass) {
        g_failures++;
        printf("  FAIL %s: expected %s, ours %s\n", name, expected, ours);
    }
    printf("TABLE|%s|%s|%s|%s\n", name, expected, ours, pass ? "PASS" : "FAIL");
    return pass;
}

bool kat_u(const char *name, unsigned long long expected, unsigned long long ours)
{
    char e[32], o[32];
    snprintf(e, sizeof(e), "%llu", expected);
    snprintf(o, sizeof(o), "%llu", ours);
    return kat(name, e, o);
}

bool kat_hex(const char *name, const char *expected_hex, const uint8_t *ours, size_t n)
{
    char *o = (char *)malloc(2 * n + 1);
    bin2hex(ours, n, o);
    bool pass = kat(name, expected_hex, o);
    free(o);
    return pass;
}

void test_platform_init(void)
{
    if (psa_crypto_init() != PSA_SUCCESS) {
        printf("psa_crypto_init failed\n");
        exit(2);
    }
    mc_crypto_psa_init(&g_psa, &g_crypto, &g_random_psa);
}

static int prng_fill(void *ctx, uint8_t *buf, size_t len)
{
    test_prng_t *p = (test_prng_t *)ctx;
    for (size_t i = 0; i < len; i++) {
        p->s ^= p->s << 13;
        p->s ^= p->s >> 7;
        p->s ^= p->s << 17;
        buf[i] = (uint8_t)(p->s >> 24);
    }
    return 0;
}

void test_prng_ops(test_prng_t *p, uint64_t seed, mc_random_ops_t *ops)
{
    p->s = seed ? seed : 0x9E3779B97F4A7C15ull;
    ops->ctx = p;
    ops->fill = prng_fill;
}
