/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * mesh_core: a portable C implementation of the Meshtastic over-the-air protocol for SimpleGo.
 * Core library only: no radio driver, no UI. See README.md and docs/ARCHITECTURE.md.
 */
#ifndef MESH_CORE_H
#define MESH_CORE_H

#include "mc_aes.h"
#include "mc_airtime.h"
#include "mc_channel.h"
#include "mc_header.h"
#include "mc_nodes.h"
#include "mc_payload.h"
#include "mc_pki.h"
#include "mc_platform.h"
#include "mc_radio.h"
#include "mc_region.h"
#include "mc_router.h"
#include "mc_types.h"

#define MESH_CORE_VERSION "0.1.0-alpha"

#endif
