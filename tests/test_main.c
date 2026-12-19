/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo) */
#include "test_util.h"

int main(void)
{
    test_platform_init();
    printf("mesh_core %s tests\n", MESH_CORE_VERSION);
    struct {
        const char *name;
        void (*fn)(void);
    } suites[] = {
        {"header", suite_header},   {"channel", suite_channel}, {"pki", suite_pki},       {"payload", suite_payload},
        {"region", suite_region},   {"airtime", suite_airtime}, {"router", suite_router},
    };
    for (size_t i = 0; i < sizeof(suites) / sizeof(suites[0]); i++) {
        int before = g_failures;
        printf("== %s\n", suites[i].name);
        suites[i].fn();
        printf("== %s: %s\n", suites[i].name, g_failures == before ? "ok" : "FAILED");
    }
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
