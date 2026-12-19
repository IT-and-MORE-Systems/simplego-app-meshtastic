# Development

## Build and test

```sh
cmake -S . -B build                    # fetches Mbed TLS 3.6.8 (checksum pinned)
cmake --build build
ctest --test-dir build --output-on-failure
```

Offline: download `mbedtls-3.6.8.tar.bz2` once and pass `-DMESH_CORE_MBEDTLS_TARBALL=/path/mbedtls-3.6.8.tar.bz2`. Without tests (library only): `-DMESH_CORE_BUILD_TESTS=OFF`; then no Mbed TLS is needed.

`build/mesh_core_tests` prints one `TABLE|name|expected|ours|PASS` line per known-answer check; `tools/test_table.py build/test_out.txt` turns them into a Markdown table.

## Test suites

| Suite | Checks against |
|---|---|
| header | firmware `encodeRadioBuffer` and receive decode; the stock PKI frame of the firmware's `test_PKC` |
| channel | firmware `Channels::getKey`, `Channels::hashFor`, `CryptoEngine::encryptPacket`, `encryptPacketCCM` |
| pki | firmware `regeneratePublicKey`, `encryptCurve25519`, `decryptCurve25519`; the stock PKI frame |
| payload | `meshtastic` Python package encodings, and the same messages re-encoded by the firmware's nanopb code |
| region | firmware region row, `modemPresetToParams`, slot hash, `computeSlotTimeMsec`, `getCWsize`, `computeTimeOnAirMsec`; RadioLib `SX126x::calculateTimeOnAir` |
| airtime | the transmit budget: stock's rolling hour, with our stricter rule (a frame is refused when it would take the hour's share above the duty cycle) |
| router | fake radio: hop limit, duplicates, relay cancel, implicit ACK, retries, PKI DMs with ACK, NodeInfo answers, budget, listen before talk, the stock frame through the receive path |

## Reference vectors

`tests/vectors/reference_vectors.{json,h}` are produced by `tools/reference/make_vectors.py` from stock references. See [../tools/reference/README.md](../tools/reference/README.md). Do not edit them by hand.

## Regenerating the protobuf code

The generated code in `third_party/meshtastic-protobufs-nanopb` comes from the vendored definitions with nanopb 0.4.9.3:

```sh
pip install nanopb==0.4.9.3
cd third_party/meshtastic-protobufs
nanopb_generator -I . -D ../meshtastic-protobufs-nanopb \
  meshtastic/mesh.proto meshtastic/portnums.proto meshtastic/channel.proto meshtastic/config.proto \
  meshtastic/module_config.proto meshtastic/atak.proto meshtastic/device_ui.proto \
  meshtastic/telemetry.proto meshtastic/xmodem.proto meshtastic/field_metadata.proto
```

## Updating to a newer Meshtastic release

1. Vendor the new protobuf tag unchanged, regenerate the nanopb code.
2. Change the pins in `tools/reference/make_vectors.py`, run it, and look at every vector that changed.
3. Re-read the firmware places listed in [PROTOCOL.md](PROTOCOL.md) at the new tag and update the line numbers.
