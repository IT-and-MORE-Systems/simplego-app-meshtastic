/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * mesh_core: the radio interface. The SX1262 driver (later, on the P4) and the fake radio of the
 * tests implement it. The radio is configured once from mc_router's modem and frequency
 * (mc_router_radio_config); after that mesh_core only sends frames and is told about received ones:
 *
 *   transmit       start sending one frame; the driver calls mc_router_tx_done() when it is done
 *   channel_busy   channel activity detection (CAD) right before a transmission
 *   receive        the driver calls mc_router_rx(frame, len, snr, rssi) for every frame with a good CRC
 */
#ifndef MESH_CORE_MC_RADIO_H
#define MESH_CORE_MC_RADIO_H

#include "mc_region.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mc_radio_config {
    uint32_t freq_hz;
    mc_modem_t modem;
    int8_t tx_power_dbm;
} mc_radio_config_t;

typedef struct mc_radio_ops {
    void *ctx;
    int (*transmit)(void *ctx, const uint8_t *frame, size_t len); /* 0 = accepted */
    bool (*channel_busy)(void *ctx);
} mc_radio_ops_t;

#ifdef __cplusplus
}
#endif

#endif
