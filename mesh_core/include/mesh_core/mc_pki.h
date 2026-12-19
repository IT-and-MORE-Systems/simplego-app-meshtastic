/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (c) 2026 IT and More Systems (SimpleGo)
 *
 * mesh_core: public-key direct messages (Meshtastic "PKI", firmware 2.5+).
 *
 *   shared key = SHA-256(X25519(own private, peer public))
 *   nonce      = first 13 bytes of: id (u32 LE) | extra nonce (u32 LE) | from (u32 LE) | 0000
 *   payload    = AES-256-CCM(Data) | 8 byte tag | extra nonce (u32 LE)      (+12 bytes)
 *   header     = channel byte 0, to = the single recipient
 * Private keys are clamped (RFC 7748) before use, as stock does when it imports a key.
 */
#ifndef MESH_CORE_MC_PKI_H
#define MESH_CORE_MC_PKI_H

#include "mc_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

void mc_pki_clamp(uint8_t priv[32]);

/* Clamp priv in place and derive its public key. */
mc_status_t mc_pki_public_key(const mc_crypto_ops_t *c, uint8_t priv[32], uint8_t pub[32]);

/* New key pair from the injected random source. */
mc_status_t mc_pki_generate(const mc_crypto_ops_t *c, const mc_random_ops_t *rnd, uint8_t priv[32], uint8_t pub[32]);

/* SHA-256 of the X25519 result. MC_ERR_WEAK_KEY for a peer key of small order (all-zero secret). */
mc_status_t mc_pki_shared_key(const mc_crypto_ops_t *c, const uint8_t priv[32], const uint8_t peer_pub[32],
                              uint8_t out[32]);

/* Encrypt with a given extra nonce (tests and replays of a known frame). */
mc_status_t mc_pki_encrypt_with_nonce(const mc_crypto_ops_t *c, const uint8_t priv[32], const uint8_t peer_pub[32],
                                      mc_node_num_t from, mc_packet_id_t id, uint32_t extra_nonce, const uint8_t *plain,
                                      size_t len, uint8_t *out, size_t out_cap, size_t *out_len);

/* Encrypt with a fresh extra nonce from the random source. */
mc_status_t mc_pki_encrypt(const mc_crypto_ops_t *c, const mc_random_ops_t *rnd, const uint8_t priv[32],
                           const uint8_t peer_pub[32], mc_node_num_t from, mc_packet_id_t id, const uint8_t *plain,
                           size_t len, uint8_t *out, size_t out_cap, size_t *out_len);

/* Decrypt a PKI payload (len includes the 12 bytes of tag and extra nonce). */
mc_status_t mc_pki_decrypt(const mc_crypto_ops_t *c, const uint8_t priv[32], const uint8_t peer_pub[32],
                           mc_node_num_t from, mc_packet_id_t id, const uint8_t *in, size_t len, uint8_t *out,
                           size_t out_cap, size_t *out_len);

#ifdef __cplusplus
}
#endif

#endif
