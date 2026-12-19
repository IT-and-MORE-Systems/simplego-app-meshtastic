# Reference harness

Produces `tests/vectors/reference_vectors.json` and `.h`: the expected values of the tests, made by stock Meshtastic code, never by `mesh_core`.

## Sources of truth

| Source | Pin | Gives |
|---|---|---|
| `meshtastic` Python package | 2.7.11 | `Data`, `User`, `Routing` protobuf encodings; channel hashes |
| Meshtastic firmware | `v2.8.3.65961e2` | its own code compiled on the PC: channel keys and hashes, AES-CTR and AES-CCM channel encryption, PKI encryption and decryption, public keys, header encode and decode, preset, slot, slot time, contention window, airtime formula; the same payloads re-encoded by its nanopb code |
| RadioLib | `5878f99` (the firmware's pin) | `SX126x::calculateTimeOnAir`, which the firmware uses for SX1262 airtime |
| Firmware unit test `test_PKC` | same tag | a stock PKI packet (header and ciphertext), its keys and plaintext |

## How it works

`make_vectors.py --work <scratch>`:

1. clones the firmware, protobufs, meshtastic/Crypto, RadioLib and nanopb at the pinned commits into the work folder (nothing goes into the repository);
2. copies `CryptoEngine.cpp/.h`, `aes-ccm.cpp/.h` and `HardwareRNG.h` from the firmware unchanged into the build folder; `extract.py` pulls single functions and statements word for word (header struct and flags, `modemPresetToParams`, `hash`, `computeTimeOnAirMsec`, `getCWsize`, `getTxDelayMsecWeightedWorst`, `computeSlotTimeMsec`, `encodeRadioBuffer`, the receive-side header decode, `xorHash`, `Channels::hashFor`, `Channels::getKey`) and records their file and line range;
3. builds the payloads with the Python package from `inputs.json`;
4. compiles `harness.cpp` (inputs in, JSON out) with the firmware pieces, the firmware's crypto library and `stubs/` (empty Arduino, logging, lock and NodeDB stand-ins that hold no protocol logic), and `harness_radiolib.cpp` with RadioLib and an empty HAL;
5. cross-checks the two channel-hash references and the public keys, then writes the vectors.

The PKI extra nonce, random in the firmware, is fed in through the `HardwareRNG` stand-in so the ciphertext is known.

## Inputs

`inputs.json` holds the test inputs. Every key in it is either published (the Meshtastic default key and its short forms) or a test key generated for this repository with a CSPRNG; each is marked. No key, node number or name of a real person or device.

## Requirements

git, a C++17 compiler (`g++`; MinGW-w64 works), Python 3.11+ with `meshtastic`, `nanopb==0.4.9.3` and `cryptography`. Runs in about a minute.

## Licence note

The harness sources here are AGPL-3.0. At run time they are compiled together with GPL-3.0 firmware files in the scratch folder; that combined program is used locally to produce test data and is not distributed.
