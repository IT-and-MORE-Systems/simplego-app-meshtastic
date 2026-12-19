# Security Policy

## Supported versions

SimpleGo Meshtastic is pre-release software (0.1.0-alpha). Only the latest commit on `main` is supported.

## Reporting a vulnerability

Please report vulnerabilities **privately** through GitHub Private Vulnerability Reporting: https://github.com/IT-and-MORE-Systems/simplego-app-meshtastic/security/advisories/new

Never open a public issue for a security problem.

- We acknowledge a report within 72 hours.
- You get a status update within 7 days.
- We follow coordinated disclosure: please give us time to fix before you publish.

## What to include

- The affected file, function or protocol step
- Steps to reproduce, or a proof of concept (a frame in hex is ideal)
- The impact you expect
- Your name or handle if you want to be credited

Do not include real keys, node identities, private captures or other people's messages in a report.

## Scope

In scope: `mesh_core` (header parsing, channel and PKI encryption, payload decoding, routing, the transmit budget), the PSA crypto port, and the reference tools in this repository.

Known limits of the Meshtastic protocol itself are not vulnerabilities of this code: channel messages are not authenticated, headers are not encrypted, direct messages have no forward secrecy. See [docs/CRYPTO.md](docs/CRYPTO.md).

Out of scope: vulnerabilities in third-party components (report them upstream: Meshtastic, nanopb, Mbed TLS).
