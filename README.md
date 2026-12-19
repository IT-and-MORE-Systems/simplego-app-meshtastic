<h1 align="center">SimpleGo Meshtastic</h1>

<p align="center"><strong>A portable C implementation of the Meshtastic over-the-air protocol for the SimpleGo Phone.</strong></p>
<p align="center">It encrypts, decrypts, routes and times Meshtastic packets so that SimpleGo can talk to stock Meshtastic nodes over LoRa.</p>

<p align="center">
  <img src="https://img.shields.io/badge/license-AGPL--3.0-blue" alt="License AGPL-3.0">
  <img src="https://img.shields.io/badge/version-0.1.0--alpha-orange" alt="Version 0.1.0-alpha">
  <img src="https://img.shields.io/badge/platform-PC%20%7C%20ESP32--P4%20(planned)-lightgrey" alt="Platform">
</p>

## State

**Core library, not yet on a device.** This repository holds `mesh_core`, the radio-independent part of the stack. It builds and is tested on a PC against values produced by stock Meshtastic code. There is no radio driver yet and nothing here has been sent over the air. The SX1262 driver for the Waveshare Core1262-HF module, the Phone App pages and the bridge to SimpleX and Bitchat come later.

## What it is

SimpleGo's Meshtastic App lets the P4 drive an SX1262 LoRa module directly and speak Meshtastic with its own stack (no second processor running the Meshtastic firmware). `mesh_core` is that stack's core:

| Part | What it does |
|---|---|
| Header | the 16 byte over-the-air header: addresses, packet id, hop limit and start, want_ack, channel hash, next hop, relay node |
| Channels | channel hash from name and key, the default key and its one-byte short forms, AES-CTR and AES-CCM channel encryption |
| Direct messages | X25519 key pairs, the shared key, AES-CCM with Meshtastic's nonce, tag and extra nonce |
| Payloads | `Data` with text messages, reactions, NodeInfo and Routing (ACK/NAK), through Meshtastic's protobuf definitions |
| Mesh logic | duplicate cache, flooding with hop limit, rebroadcast timing by signal quality, want_ack with retries, node list |
| Region and preset | EU868 with LongFast: frequency slot, modem parameters, airtime per packet, the hourly transmit budget (no frame may take the hour above 10 %) |
| Radio interface | send a frame, receive with signal values, channel activity; a fake radio for the tests |

Crypto, clock, random numbers and the radio come in through small interfaces. `ports/psa` implements the crypto on the PSA Crypto API (Mbed TLS on the PC, ESP-IDF on the P4).

## Security and encryption

| Traffic | Protection | Note |
|---|---|---|
| Channel messages | AES-128/256-CTR under the channel key | no authentication; anyone with the key reads and can alter them |
| AEAD channels (Meshtastic 2.8.1+) | AES-CCM, 12 byte tag | authenticated |
| Direct messages | X25519 + SHA-256 + AES-256-CCM, 8 byte tag | no forward secrecy |
| Headers | not encrypted | sender, recipient, packet id and sizes are visible to everyone |

The default channel key is public. See [docs/CRYPTO.md](docs/CRYPTO.md).

## Use cases

- Talk to stock Meshtastic phones and nodes from the SimpleGo Phone without a second board.
- Later: bridge Meshtastic channels and direct messages to SimpleX and Bitchat on the Phone.

## Getting started

Needs CMake 3.16+, a C11 compiler (GCC or Clang; MinGW on Windows works) and network access for Mbed TLS on the first configure.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The tests compare against stock reference values in `tests/vectors/`. How those are produced: [tools/reference/README.md](tools/reference/README.md).

## Documentation

| Document | Content |
|---|---|
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | parts, data flow, trust boundaries |
| [docs/PROTOCOL.md](docs/PROTOCOL.md) | every protocol rule with the firmware file and line it was matched against |
| [docs/CRYPTO.md](docs/CRYPTO.md) | what is encrypted how, keys, limits |
| [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) | build, tests, regenerating vectors and protobuf code |
| [docs/LEGAL.md](docs/LEGAL.md) | third-party components and their licences |
| [docs/DISCLAIMER.md](docs/DISCLAIMER.md) | disclaimer (EN/DE) |
| [docs/TRADEMARK.md](docs/TRADEMARK.md) | trademark notice (EN/DE) |

## Licence

| Part | Licence |
|---|---|
| Our code (`mesh_core`, `ports`, `tests`, `tools`) | GNU AGPL-3.0 ([LICENSE](LICENSE)) |
| Meshtastic protobuf definitions (`third_party/meshtastic-protobufs`) | GPL-3.0-only, vendored unchanged |
| Code generated from them (`third_party/meshtastic-protobufs-nanopb`) | GPL-3.0-only |
| nanopb runtime (`third_party/nanopb`) | zlib |

See [docs/LEGAL.md](docs/LEGAL.md).

## Acknowledgments

[Meshtastic](https://github.com/meshtastic) for the protocol, its documentation and protobuf definitions, [nanopb](https://github.com/nanopb/nanopb), [Mbed TLS](https://github.com/Mbed-TLS/mbedtls), [RadioLib](https://github.com/jgromes/RadioLib) (used by the reference harness).

---

<p align="center">
  <i>SimpleGo is an independent open-source project by IT &amp; MORE Systems, Recklinghausen, Germany.</i><br>
  <i>Meshtastic is a trademark of its owner, named here only to describe interoperability.</i><br>
  <i>It is not affiliated with or endorsed by any third party. See <a href="docs/DISCLAIMER.md">docs/DISCLAIMER.md</a> for full legal notices.</i>
</p>
