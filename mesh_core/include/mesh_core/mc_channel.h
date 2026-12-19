/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * mesh_core: channels. A channel has a name and a pre-shared key; its one-byte hash goes into
 * the header so receivers know which key to try.
 *
 *   key from the configured PSK: 1 byte 0 = no encryption; 1 byte n (1..255) = the published
 *     default key with its last byte raised by n-1; 2..15 bytes padded with zeros to 16;
 *     17..31 bytes padded to 32; 16 and 32 bytes as given.
 *   hash = XOR of the name bytes ^ XOR of the key bytes (^ 0xAE for AEAD channels).
 *     An empty name hashes as the modem preset's display name ("LongFast").
 *   AES-CTR (the usual channel): initial block = id (u64 LE) | from (u32 LE) | 0000.
 *   AES-CCM (channels with use_aead, firmware 2.8.1+): nonce = first 13 bytes of that block,
 *     AAD = from (u32 LE) | to (u32 LE), 12 byte tag appended.
 */
#ifndef MESH_CORE_MC_CHANNEL_H
#define MESH_CORE_MC_CHANNEL_H

#include "mc_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MC_CHANNEL_NAME_MAX 11u /* ChannelSettings.name holds 11 characters */
#define MC_AEAD_HASH_XOR 0xAEu

/* The published Meshtastic default channel key (short form 0x01). Not a secret. */
extern const uint8_t mc_default_psk[16];

typedef struct mc_channel {
    char name[MC_CHANNEL_NAME_MAX + 1]; /* as configured; "" = the default channel */
    uint8_t key[32];
    int8_t key_len; /* 16 or 32; 0 = no encryption; -1 = unusable */
    bool aead;
    uint8_t hash;
} mc_channel_t;

uint8_t mc_xor_hash(const uint8_t *p, size_t len);

/* Expand a configured PSK (0..32 bytes) into the key actually used. key_len -1 for psk_len > 32. */
void mc_channel_expand_psk(const uint8_t *psk, size_t psk_len, uint8_t key[32], int8_t *key_len);

/* Hash for a name and key; -1 for an unusable key. */
int mc_channel_hash(const char *effective_name, const uint8_t *key, int8_t key_len, bool aead);

/* Set up a channel. preset_name is the modem preset's display name, used for an empty name.
 * A channel named "Default" is treated as "" (stock). AEAD without a key is switched off (stock). */
mc_status_t mc_channel_setup(mc_channel_t *ch, const char *name, const uint8_t *psk, size_t psk_len, bool aead,
                             const char *preset_name);

/* Same as setup with the published default key (short form 0x01). */
mc_status_t mc_channel_setup_default(mc_channel_t *ch, const char *preset_name);

/* Encrypt a protobuf `Data` for this channel. out_cap must hold len (+12 for AEAD). */
mc_status_t mc_channel_encrypt(const mc_crypto_ops_t *c, const mc_channel_t *ch, mc_node_num_t from, mc_node_num_t to,
                               mc_packet_id_t id, const uint8_t *plain, size_t len, uint8_t *out, size_t out_cap,
                               size_t *out_len);

/* Decrypt. AEAD: MC_ERR_AUTH when the tag fails, no fallback to CTR. */
mc_status_t mc_channel_decrypt(const mc_crypto_ops_t *c, const mc_channel_t *ch, mc_node_num_t from, mc_node_num_t to,
                               mc_packet_id_t id, const uint8_t *in, size_t len, uint8_t *out, size_t out_cap,
                               size_t *out_len);

/* The 16 byte block (id u64 LE, from u32 LE, extra u32 LE or zero) both channel modes and PKI use. */
void mc_nonce_block(mc_node_num_t from, mc_packet_id_t id, uint32_t extra, uint8_t out[16]);

#ifdef __cplusplus
}
#endif

#endif
