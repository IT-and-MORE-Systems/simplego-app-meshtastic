# Legal overview

## Documents

| Document | Content |
|---|---|
| [../LICENSE](../LICENSE) | GNU Affero General Public License 3.0, for our code |
| [DISCLAIMER.md](DISCLAIMER.md) | disclaimer, English and German |
| [TRADEMARK.md](TRADEMARK.md) | trademark notice, English and German |
| [../SECURITY.md](../SECURITY.md) | how to report vulnerabilities |

## Our code

`mesh_core/`, `ports/`, `tests/` (except the generated vector data), `tools/`: AGPL-3.0-only, Copyright IT and More Systems. Written from the documented behaviour of Meshtastic; no code from the Meshtastic firmware was copied. The firmware was read to match its behaviour; [PROTOCOL.md](PROTOCOL.md) names the file and line of every rule.

## Third-party components

| Component | Version | Licence | Where | How it is used | Source |
|---|---|---|---|---|---|
| Meshtastic protobuf definitions | tag v2.8.3 (62b09ed) | GPL-3.0-only | `third_party/meshtastic-protobufs/` | vendored unchanged | https://github.com/meshtastic/protobufs |
| Code generated from them by nanopb | nanopb 0.4.9.3 | GPL-3.0-only (as the definitions) | `third_party/meshtastic-protobufs-nanopb/` | compiled and linked into `mesh_core` | generated here, see that folder's README |
| nanopb runtime | 0.4.9.3 | zlib | `third_party/nanopb/` | compiled and linked | https://github.com/nanopb/nanopb |
| Mbed TLS | 3.6.8 | Apache-2.0 OR GPL-2.0-or-later (used as Apache-2.0) | fetched at build time, not in the repository | PSA crypto for the PC tests | https://github.com/Mbed-TLS/mbedtls |
| ESP-IDF (later, on the P4) | 6.1.x | Apache-2.0 | not in the repository | PSA crypto, drivers | https://github.com/espressif/esp-idf |

## Tools only (not part of the library, not distributed)

| Component | Licence | Use |
|---|---|---|
| Meshtastic firmware v2.8.3.65961e2 | GPL-3.0-only | `tools/reference` fetches it at run time and compiles some of its files on the PC to produce expected test values; nothing of it is stored here |
| meshtastic/Crypto (9ceb213) | MIT | the firmware's crypto library, same purpose |
| RadioLib (5878f99) | MIT | time on air reference, same purpose |
| `meshtastic` Python package 2.7.11 | GPL-3.0-only | protobuf encodings and channel hashes as expected values |
| `cryptography` (Python) | Apache-2.0 OR BSD-3-Clause | test key handling in the tools |

The values in `tests/vectors/` are data produced by these references from our own inputs (`tools/reference/inputs.json`).

## Open point

**Legal to confirm the GPL-3.0 / AGPL-3.0 combination.** The generated protobuf code is GPL-3.0-only and is linked with our AGPL-3.0 code. Section 13 of both licences allows combining a GPL-3.0 work with an AGPL-3.0 work into one program, each part keeping its licence (the GPL part's terms stay GPL-3.0; the combination as a whole is subject to AGPL-3.0 section 13 for network use). This reading is ours and needs Legal's confirmation before a release.
