/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * mesh_core: the `Data` payload inside a packet (Meshtastic protobufs, nanopb generated code in
 * third_party/meshtastic-protobufs-nanopb, GPL-3.0-only).
 *
 * Port numbers handled first: TEXT_MESSAGE_APP (1), NODEINFO_APP (4, payload `User`),
 * ROUTING_APP (5, payload `Routing`: ACK = error_reason NONE with request_id = acked id).
 * A reaction is a text message whose payload is the emoji, with emoji = 1 and reply_id = the id of
 * the message it reacts to (Data fields 7 and 8).
 */
#ifndef MESH_CORE_MC_PAYLOAD_H
#define MESH_CORE_MC_PAYLOAD_H

#include "mc_types.h"
#include "meshtastic/mesh.pb.h"
#include "meshtastic/portnums.pb.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MC_BITFIELD_OK_TO_MQTT 0x01u
#define MC_BITFIELD_WANT_RESPONSE 0x02u

mc_status_t mc_data_encode(const meshtastic_Data *d, uint8_t *out, size_t out_cap, size_t *out_len);

/* MC_ERR_DECODE when the bytes are not a Data or the portnum is 0 (stock treats both as a wrong key). */
mc_status_t mc_data_decode(const uint8_t *in, size_t len, meshtastic_Data *d);

mc_status_t mc_data_text(meshtastic_Data *d, const char *utf8, size_t len);
mc_status_t mc_data_reaction(meshtastic_Data *d, const char *emoji_utf8, mc_packet_id_t reply_to);
mc_status_t mc_data_nodeinfo(meshtastic_Data *d, const meshtastic_User *user, bool want_response);
mc_status_t mc_data_routing(meshtastic_Data *d, meshtastic_Routing_Error err, mc_packet_id_t request_id);

mc_status_t mc_data_get_user(const meshtastic_Data *d, meshtastic_User *user);
mc_status_t mc_data_get_routing(const meshtastic_Data *d, meshtastic_Routing *r);
bool mc_data_is_reaction(const meshtastic_Data *d);

/* What stock does to every packet it originates: bitfield present, bit 0 = OK to MQTT,
 * bit 1 = want_response. SimpleGo passes ok_to_mqtt = false unless the user allows it. */
void mc_data_mark_outgoing(meshtastic_Data *d, bool ok_to_mqtt);

/* "!" plus the node number as eight lower-case hex digits, the User.id form. */
void mc_user_id_for(mc_node_num_t n, char out[16]);

#ifdef __cplusplus
}
#endif

#endif
