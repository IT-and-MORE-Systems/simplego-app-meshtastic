# Architecture

## Parts

```
            App (later: Phone pages, bridge hub)
                 |  mc_router_send_*        ^  events (rx, delivered, failed, node)
                 v                          |
  +--------------------------- mesh_core ----------------------------+
  |  mc_router   duplicate cache, flooding, relay timing, want_ack,  |
  |              retries, ACK/NAK, NodeInfo answers                  |
  |  mc_nodes    node list (last heard, hops, SNR/RSSI, public key)  |
  |  mc_airtime  transmit budget (rolling hour), channel use         |
  |  mc_payload  Data / User / Routing (nanopb, Meshtastic protos)   |
  |  mc_channel  hash, keys, AES-CTR / AES-CCM                       |
  |  mc_pki      X25519 + SHA-256 + AES-CCM direct messages          |
  |  mc_aes      CTR and CCM on a single-block AES                   |
  |  mc_header   16 byte over-the-air header                         |
  |  mc_region   EU868, presets, slot, airtime, slot time, CW        |
  +------------------------------------------------------------------+
        | mc_crypto_ops / mc_random_ops    | mc_clock_ops   | mc_radio_ops
        v                                  v                v
   ports/psa (PSA Crypto:            host clock       SX1262 driver (later)
   Mbed TLS on PC, ESP-IDF on P4)                     tests/fake_radio.c
```

`mesh_core` allocates nothing. The host passes the storage for the node list and the duplicate cache (on the P4: PSRAM), and the router keeps fixed queues (16 frames to send, 8 packets waiting for an ACK). `sizeof(mc_router_t)` is about 7 KB plus the host's tables.

## Data flow

**Receive:** the radio driver calls `mc_router_rx(frame, len, snr, rssi)`. The header is read; our own packet heard back ends its retries (implicit ACK); a duplicate cancels our queued relay of it; otherwise the payload is decrypted (PKI when channel byte 0 and addressed to us, else every channel whose hash matches), the node list is updated, ACKs and NAKs are answered or consumed, the App gets an event, and the frame is queued for relaying with the ciphertext unchanged if hops are left.

**Send:** `mc_router_send` checks the transmit budget, encodes the `Data`, encrypts it (PKI for direct messages to a node whose key we know, else the channel), and queues the frame with a random contention delay. `mc_router_poll` starts due frames after a channel activity check and runs the retransmission timers; the driver reports the end of each transmission with `mc_router_tx_done`, which books the airtime.

## Trust boundaries

| Boundary | What crosses | Rule |
|---|---|---|
| Air -> mesh_core | any bytes | headers are parsed with length checks; decryption failures and malformed protobufs drop the packet; nothing from the air is trusted to be from who it claims unless it arrived as a PKI direct message |
| mesh_core -> App | decoded `Data`, sender, `pki` flag | the App must show channel messages as unauthenticated: anyone with the channel key can send them under any sender number |
| Host -> mesh_core | keys, channels, configuration | private keys stay in `mc_router_t` and are wiped by `mc_router_wipe` |
| mesh_core -> radio | frames | only after the transmit budget check; the radio driver must enforce frequency and power limits too |

## Not here yet

The SX1262 driver and its ESP-IDF component, the Phone App pages, persistence of keys and channels (sealed storage), the bridge hub, positions and telemetry.
