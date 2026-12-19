# Contributing to SimpleGo Meshtastic

Thank you for your interest. Please read the [Code of Conduct](CODE_OF_CONDUCT.md) first.

## Before you start

- Open an issue to discuss larger changes before you write code.
- Security problems go through [SECURITY.md](SECURITY.md), never through a public issue.
- Read [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) and [docs/PROTOCOL.md](docs/PROTOCOL.md).

## Types of contributions

Bug reports, documentation fixes, tests, new known-answer vectors from stock Meshtastic, and focused code changes are welcome.

## Development setup

| Tool | Version |
|---|---|
| CMake | 3.16 or newer |
| C compiler | C11 (GCC 13 and MinGW-w64 GCC 13 are tested) |
| Mbed TLS | 3.6.8 (fetched by CMake) |
| Python | 3.11+ for the tools (`meshtastic`, `nanopb`, `cryptography`) |

See [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).

## Coding rules

- Write protocol code from the documented behaviour. Do not copy code from the Meshtastic firmware (GPL-3.0) into `mesh_core`. Every protocol rule gets a row in [docs/PROTOCOL.md](docs/PROTOCOL.md) with the firmware file and line it was matched against.
- Expected test values come from stock references (the `meshtastic` Python package or firmware code run by `tools/reference`), never from our own code.
- Plain C11, no allocation inside `mesh_core`, no platform headers outside `ports/`.
- No secrets, real node identities, private captures or real channel keys in Git. Test keys are generated or published ones and are marked as such.
- New source files carry an `SPDX-License-Identifier: AGPL-3.0-only` line.
- Third-party code must have a licence compatible with AGPL-3.0 and be listed in [docs/LEGAL.md](docs/LEGAL.md).

## Commit style

[Conventional Commits](https://www.conventionalcommits.org): `feat:`, `fix:`, `docs:`, `chore:`, `test:`, `refactor:`, with a scope per module where it helps (`feat(channel):`).

## Pull requests

1. Fork and branch from `main`.
2. Describe what changed and how you checked it (`ctest` output).
3. Link the issue, if any.
4. Keep the pull request to one topic.

By contributing you agree that your contribution is licensed under AGPL-3.0.
