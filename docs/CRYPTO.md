# Cryptography

What Meshtastic encrypts, how `mesh_core` does it, and where the protocol's limits are. The exact byte layouts and the firmware lines they were matched against are in [PROTOCOL.md](PROTOCOL.md).

## Primitives

All primitives come from the host through `mc_crypto_ops_t`: one AES block (128 or 256 bit key, encrypt direction), SHA-256, X25519 and a random source. `ports/psa` maps them to the PSA Crypto API. `mesh_core` builds CTR and CCM itself on the block function (NIST SP 800-38A, RFC 3610) and wipes keys and plaintext buffers after use.

## Channel messages

- Key: the channel's pre-shared key, 16 bytes (AES-128) or 32 bytes (AES-256). The one-byte short form `0x01` stands for a published default key: **every Meshtastic user can read the default channel**.
- Mode: AES-CTR with an initial block made of the packet id and the sender number. There is **no authentication**: anyone with the key can forge or alter messages and claim any sender number. Bit flips in the ciphertext flip the same bits in the plaintext.
- AEAD channels (Meshtastic 2.8.1+): AES-CCM with a 12 byte tag, sender and recipient numbers as associated data. Authenticated against outsiders, but every key holder can still write as any sender.
- The channel hash in the header is one byte and leaks which channel (name and key) a packet belongs to.

## Direct messages (PKI)

- Each node has an X25519 key pair; the public key travels in NodeInfo. The first key seen for a node is kept (trust on first use); a later NodeInfo with another key is refused and reported to the App.
- Shared key: SHA-256 of the X25519 result. Same key in both directions, for every message, for as long as the key pairs live: **no forward secrecy**.
- Mode: AES-256-CCM, 8 byte tag, nonce from packet id, sender number and a 4 byte random extra nonce sent with the packet.
- Peer keys of small order (all-zero shared secret) are refused.

## What is not protected

- Headers: sender, recipient, packet id, hop counts and the channel hash are in clear text.
- Sizes: the ciphertext is as long as the plaintext; message length is visible.
- Timing and signal: who transmits when can be observed by anyone with a receiver.
- NodeInfo is channel-encrypted only and carries names and the public key.

## Keys in mesh_core

The router holds our private key and the channel keys in RAM. `mc_router_wipe` clears them together with the node list and the queues (for the App's Deactivated state and Erase all). Storing keys across restarts is the host's job (sealed storage on the Phone), not part of this run.

## Not done here

XEdDSA signatures and ACK proofs (Meshtastic 2.8 extensions; stock accepts packets without them in its default setting) are not implemented. The code has not been audited.
