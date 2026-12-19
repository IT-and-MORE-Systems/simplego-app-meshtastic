/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo) */
#include "mesh_core/mc_payload.h"

#include <stdio.h>
#include <string.h>

#include <pb_decode.h>
#include <pb_encode.h>

mc_status_t mc_data_encode(const meshtastic_Data *d, uint8_t *out, size_t out_cap, size_t *out_len)
{
    if (!d || !out || !out_len)
        return MC_ERR_ARG;
    pb_ostream_t s = pb_ostream_from_buffer(out, out_cap);
    if (!pb_encode(&s, meshtastic_Data_fields, d))
        return MC_ERR_TOO_LARGE;
    *out_len = s.bytes_written;
    return MC_OK;
}

mc_status_t mc_data_decode(const uint8_t *in, size_t len, meshtastic_Data *d)
{
    if (!d || (len && !in))
        return MC_ERR_ARG;
    memset(d, 0, sizeof(*d));
    pb_istream_t s = pb_istream_from_buffer(in, len);
    if (!pb_decode(&s, meshtastic_Data_fields, d))
        return MC_ERR_DECODE;
    if (d->portnum == meshtastic_PortNum_UNKNOWN_APP)
        return MC_ERR_DECODE;
    return MC_OK;
}

static mc_status_t set_payload(meshtastic_Data *d, const void *p, size_t len)
{
    if (len > sizeof(d->payload.bytes))
        return MC_ERR_TOO_LARGE;
    if (len)
        memcpy(d->payload.bytes, p, len);
    d->payload.size = (pb_size_t)len;
    return MC_OK;
}

mc_status_t mc_data_text(meshtastic_Data *d, const char *utf8, size_t len)
{
    if (!d || (len && !utf8))
        return MC_ERR_ARG;
    memset(d, 0, sizeof(*d));
    d->portnum = meshtastic_PortNum_TEXT_MESSAGE_APP;
    return set_payload(d, utf8, len);
}

mc_status_t mc_data_reaction(meshtastic_Data *d, const char *emoji_utf8, mc_packet_id_t reply_to)
{
    if (!emoji_utf8)
        return MC_ERR_ARG;
    mc_status_t st = mc_data_text(d, emoji_utf8, strlen(emoji_utf8));
    if (st != MC_OK)
        return st;
    d->reply_id = reply_to;
    d->emoji = 1;
    return MC_OK;
}

mc_status_t mc_data_nodeinfo(meshtastic_Data *d, const meshtastic_User *user, bool want_response)
{
    if (!d || !user)
        return MC_ERR_ARG;
    memset(d, 0, sizeof(*d));
    d->portnum = meshtastic_PortNum_NODEINFO_APP;
    d->want_response = want_response;
    pb_ostream_t s = pb_ostream_from_buffer(d->payload.bytes, sizeof(d->payload.bytes));
    if (!pb_encode(&s, meshtastic_User_fields, user))
        return MC_ERR_TOO_LARGE;
    d->payload.size = (pb_size_t)s.bytes_written;
    return MC_OK;
}

mc_status_t mc_data_routing(meshtastic_Data *d, meshtastic_Routing_Error err, mc_packet_id_t request_id)
{
    if (!d)
        return MC_ERR_ARG;
    memset(d, 0, sizeof(*d));
    meshtastic_Routing r = meshtastic_Routing_init_zero;
    r.which_variant = meshtastic_Routing_error_reason_tag;
    r.error_reason = err;
    d->portnum = meshtastic_PortNum_ROUTING_APP;
    d->request_id = request_id;
    pb_ostream_t s = pb_ostream_from_buffer(d->payload.bytes, sizeof(d->payload.bytes));
    if (!pb_encode(&s, meshtastic_Routing_fields, &r))
        return MC_ERR_TOO_LARGE;
    d->payload.size = (pb_size_t)s.bytes_written;
    return MC_OK;
}

mc_status_t mc_data_get_user(const meshtastic_Data *d, meshtastic_User *user)
{
    if (!d || !user || d->portnum != meshtastic_PortNum_NODEINFO_APP)
        return MC_ERR_ARG;
    memset(user, 0, sizeof(*user));
    pb_istream_t s = pb_istream_from_buffer(d->payload.bytes, d->payload.size);
    return pb_decode(&s, meshtastic_User_fields, user) ? MC_OK : MC_ERR_DECODE;
}

mc_status_t mc_data_get_routing(const meshtastic_Data *d, meshtastic_Routing *r)
{
    if (!d || !r || d->portnum != meshtastic_PortNum_ROUTING_APP)
        return MC_ERR_ARG;
    memset(r, 0, sizeof(*r));
    pb_istream_t s = pb_istream_from_buffer(d->payload.bytes, d->payload.size);
    return pb_decode(&s, meshtastic_Routing_fields, r) ? MC_OK : MC_ERR_DECODE;
}

bool mc_data_is_reaction(const meshtastic_Data *d)
{
    return d && d->portnum == meshtastic_PortNum_TEXT_MESSAGE_APP && d->emoji != 0 && d->reply_id != 0;
}

void mc_data_mark_outgoing(meshtastic_Data *d, bool ok_to_mqtt)
{
    d->has_bitfield = true;
    if (ok_to_mqtt)
        d->bitfield |= MC_BITFIELD_OK_TO_MQTT;
    if (d->want_response)
        d->bitfield |= MC_BITFIELD_WANT_RESPONSE;
    d->xeddsa_signature.size = 0; /* this stack does not sign (open point, see docs/PROTOCOL.md) */
}

void mc_user_id_for(mc_node_num_t n, char out[16])
{
    snprintf(out, 16, "!%08x", (unsigned)n);
}
