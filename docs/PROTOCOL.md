# Protocol rules and where they were matched

`mesh_core` is written from the documented behaviour of stock Meshtastic. Every rule below was read in, and its tests were checked against, the pinned firmware:

| Reference | Pin |
|---|---|
| Meshtastic firmware | tag `v2.8.3.65961e2`, commit `65961e2cd524f1746e855357c1991a9d3f639892` (GitHub marks 2.8.x as pre-release; the newest non-pre-release is 2.7.26) |
| Meshtastic protobufs | tag `v2.8.3`, commit `62b09edf40711fd7bd17804b2fa62ba327fcea60` (the firmware tag's submodule points at the slightly newer `ae43c7ce`, which adds hardware model and display fields only) |
| RadioLib (time on air) | commit `5878f990bdb4c95c75494a21562c0c5a49659c6f`, the one the firmware tag pins |
| meshtastic/Crypto | commit `9ceb213b3967246ade4394a8ba8895dddffb4366`, the one the firmware tag pins |
| nanopb | `0.4.9.3`, as the firmware tag pins |

No firmware code was copied into this repository. Paths are relative to the firmware checkout; line numbers are those of the pinned tag. The reference harness (`tools/reference/`) compiled the functions marked "run" on the PC to produce the expected test values.

## 1. Over-the-air header

| Rule | mesh_core | Firmware | Run |
|---|---|---|---|
| 16 byte header: to, from, id (u32 little endian), flags, channel, next_hop, relay_node | `mc_header.c` | `src/mesh/RadioInterface.h:22`, `:36-56` (PacketHeader) | yes |
| flags: bits 0-2 hop_limit, bit 3 want_ack, bit 4 via_mqtt, bits 5-7 hop_start | `mc_header.c` | `src/mesh/RadioInterface.h:26-30` | yes |
| encode; a hop_limit above 7 is sent as 3 | `mc_header_encode` | `src/mesh/RadioInterface.cpp:1687-1720` (`:1699`) | yes |
| decode; hop_start 0 (sender older than 2.3) makes next_hop and relay_node invalid (read as 0) | `mc_header_decode` | `src/mesh/RadioLibInterface.cpp:1021-1032` | yes |
| a frame with from = 0 is ignored | `mc_header_decode` | `src/mesh/RadioLibInterface.cpp:1006` | |
| HOP_MAX 7, default hop limit 3 | `mc_types.h` | `src/mesh/MeshTypes.h:38`, `:41` | |
| frame at most 255 bytes; PKI overhead 12, AEAD overhead 12 | `mc_types.h` | `src/mesh/RadioInterface.h:21-24` | |
| packet id: 10 bit rolling counter in the low bits, 22 random bits above | `gen_id` in `mc_router.c` | `src/mesh/Router.cpp:382-402`, `src/mesh/MeshTypes.h:20` | |

## 2. Channels

| Rule | mesh_core | Firmware | Run |
|---|---|---|---|
| hash = XOR of name bytes ^ XOR of key bytes | `mc_channel_hash` | `src/mesh/Channels.cpp:27-33`, `:44-60` | yes |
| AEAD channels: hash ^ 0xAE | `mc_channel_hash` | `src/mesh/Channels.cpp:58` | yes |
| empty name hashes as the preset's display name ("LongFast") | `mc_channel_setup` | `src/mesh/Channels.cpp:434-450`, `src/DisplayFormatters.cpp:37` | yes |
| name "Default" means "" | `mc_channel_setup` | `src/mesh/Channels.cpp:82` | |
| AEAD without a key is switched off | `mc_channel_setup` | `src/mesh/Channels.cpp:87` | |
| PSK 1 byte: 0 = no encryption, n = default key with the last byte + n - 1 | `mc_channel_expand_psk` | `src/mesh/Channels.cpp:274-287` | yes |
| PSK shorter than 16 padded to 16, 17..31 padded to 32 | `mc_channel_expand_psk` | `src/mesh/Channels.cpp:288-297` | |
| a secondary channel without a PSK uses the primary's key | `mc_router_set_channel` | `src/mesh/Channels.cpp:268` | |
| the published default key | `mc_default_psk` | `src/mesh/Channels.h:170` | yes |
| AES-CTR: block = id (u64 LE) \| from (u32 LE) \| 0, 32 bit big-endian counter in the last 4 bytes | `mc_aes_ctr`, `mc_nonce_block` | `src/mesh/CryptoEngine.cpp:655-680` (`:678`), `:685-694` | yes |
| AES-CCM channels (2.8.1+): L = 2 (13 byte nonce from that block), AAD = from \| to (u32 LE), 12 byte tag; no CTR fallback | `mc_channel_encrypt/decrypt` | `src/mesh/CryptoEngine.cpp:581-621`, `src/mesh/CryptoEngine.h:152-155`, `src/mesh/aes-ccm.cpp:145`, `src/mesh/Router.cpp:1112-1125` | yes |
| decoding tries every channel whose hash matches; a Data with portnum 0 counts as a wrong key | `try_decode` | `src/mesh/Router.cpp:1101-1136` | |
| a text message to us that arrives channel-encrypted is rejected ("legacy DM") | `try_decode` | `src/mesh/Router.cpp:1140` | |

## 3. Public-key direct messages

| Rule | mesh_core | Firmware | Run |
|---|---|---|---|
| private keys are clamped; public key = X25519(priv, base point) | `mc_pki_public_key` | `src/mesh/CryptoEngine.cpp:69-95` | yes |
| shared key = SHA-256(X25519(own private, peer public)); small-order results refused | `mc_pki_shared_key` | `src/mesh/CryptoEngine.cpp:405-468` (`:459`), `:516-528` | yes |
| nonce: id (u32 LE) \| extra nonce (u32 LE) \| from (u32 LE) \| 0, first 13 bytes used | `mc_nonce_block` | `src/mesh/CryptoEngine.cpp:685-694` | yes |
| payload = AES-256-CCM, 8 byte tag, then the 4 byte extra nonce (random per packet) | `mc_pki_encrypt` | `src/mesh/CryptoEngine.cpp:295-319` (`:315`) | yes |
| decrypt reads the extra nonce from the last 4 bytes | `mc_pki_decrypt` | `src/mesh/CryptoEngine.cpp:332-351` | yes |
| PKI packets carry channel byte 0 | `send_internal` | `src/mesh/Router.cpp:1432` | yes (stock frame) |
| receive: PKI is tried when channel = 0, to = us, length > 12, sender key known | `try_decode` | `src/mesh/Router.cpp:1013-1015` | |
| send: PKI for a direct message we originate when we have keys, except Traceroute, NodeInfo, Routing, Position | `port_allows_pkc` | `src/mesh/Router.cpp:1245-1268` | |
| a direct message to a node without a known key is refused (no legacy DM) | `send_internal` | `src/mesh/Router.cpp:1414-1418` | |
| the first public key heard for a node is kept; a NodeInfo without it or with another one is dropped | `mc_nodes_set_user` | `src/mesh/NodeDB.cpp:4098-4103` | |

## 4. Payloads

| Rule | mesh_core | Firmware / protobufs | Run |
|---|---|---|---|
| `Data`: portnum 1, payload 2, want_response 3, request_id 6, reply_id 7, emoji 8, bitfield 9 | `mc_payload.c` | `meshtastic/mesh.proto` (message Data) | yes (Python package and firmware nanopb) |
| packets we originate carry the bitfield: bit 0 OK to MQTT, bit 1 want_response | `mc_data_mark_outgoing` | `src/mesh/Router.cpp:1312-1316` | yes |
| ACK = Routing { error_reason NONE } on port 5, request_id = acked id; NAK = other error_reason | `mc_data_routing` | `src/mesh/MeshModule.cpp:56-79` | yes |
| reaction = text whose payload is the emoji, emoji = 1, reply_id = the message reacted to | `mc_data_reaction` | `meshtastic/mesh.proto` (Data.emoji, Data.reply_id) | yes |
| Data.payload at most 233 bytes | `MC_DATA_PAYLOAD_MAX` | `meshtastic/mesh.proto` (Constants.DATA_PAYLOAD_LEN) | |

## 5. Mesh logic (CLIENT role)

| Rule | mesh_core | Firmware | Run |
|---|---|---|---|
| duplicate cache keyed by (sender, id), oldest entry replaced, 100 entries or more | `hist_*` in `mc_router.c` | `src/mesh/PacketHistory.cpp:66-220`, `src/mesh/mesh-pb-constants.h:135` | |
| a duplicate cancels our queued relay of it (CLIENT role) | `cancel_relay` | `src/mesh/FloodingRouter.cpp:128-174` | |
| a duplicate repeated by its original sender (hop_start == hop_limit) is handled again if nothing is queued; a want_ack packet to us is answered with a hop-0 ACK without want_ack, not with the response hop limit | `mc_router_rx` | `src/mesh/FloodingRouter.cpp:50-58`, `src/mesh/NextHopRouter.cpp:165-175` | |
| a copy with more hops left replaces the queued relay | `mc_router_rx` | `src/mesh/FloodingRouter.cpp:69-103` | |
| rebroadcast when not to us, not from us, hop_limit > 0, id != 0, and next_hop is 0 or us; ciphertext unchanged, hop_limit - 1, relay_node = us | `perhaps_rebroadcast` | `src/mesh/NextHopRouter.cpp:247-300`, `:30-75` (opaque frames) | |
| CLIENT role always decrements the hop limit | `perhaps_rebroadcast` | `src/mesh/Router.cpp:259-274` | |
| want_ack is never set on broadcasts over the air | `send_internal`, `perhaps_rebroadcast` | `src/mesh/Router.cpp:606-607` | |
| an ACK or reply to someone else's direct message cancels our relay of the original | `handle_decoded` | `src/mesh/FloodingRouter.cpp:204-212`, `src/mesh/NextHopRouter.cpp:233-237` | |
| relay delay: 2 * CWmax slots + random(0, 2^CW) slots, CW = map(SNR, -20..10 dB, 3..8) | `relay_tx_delay`, `mc_cw_from_snr` | `src/mesh/RadioInterface.cpp:884-943` | yes (CW table) |
| own sends: random(0, 2^CW) slots, CW from channel utilisation 0..100 % | `own_tx_delay` | `src/mesh/RadioInterface.cpp:872-881`, `src/mesh/RadioLibInterface.cpp:723-753` | |
| slot time = (SX126x CAD 4 symbols + 0.5) symbol times + 7.6 ms | `mc_slot_time_ms` | `src/mesh/RadioInterface.cpp:1595-1615`, `src/mesh/SX126xInterface.h:105` | yes |
| listen before talk: channel activity reschedules the frame | `run_transmit` | `src/mesh/RadioLibInterface.cpp:692-697` | |
| want_ack: direct messages 5 attempts, broadcasts 3, then MAX_RETRANSMIT | `send_internal`, `run_retransmissions` | `src/mesh/ReliableRouter.cpp:27-63`, `src/mesh/NextHopRouter.h:113-115`, `src/mesh/NextHopRouter.cpp:99-104`, `:463-560` | |
| retransmission timeout = 2 * airtime + (2^CW + 2 CWmax + 2^5) slots + 4500 ms (airtime of the frame plus 16 bytes, as stock counts it) | `mc_router_retransmit_ms` | `src/mesh/RadioInterface.cpp:856-869`, `src/mesh/RadioInterface.h:117-120` | |
| pending timers move on by the airtime of every frame heard or sent | `pending_extend` | `src/mesh/ReliableRouter.cpp:52-56`, `:105-109` | |
| implicit ACK: our own packet heard relayed ends the retries | `mc_router_rx` | `src/mesh/ReliableRouter.cpp:66-92` | |
| ACK to want_ack packets for us; hop limit for the answer from the hops used | `handle_decoded`, `mc_router_response_hop_limit` | `src/mesh/ReliableRouter.cpp:126-165`, `src/modules/RoutingModule.cpp:64-81` | |
| the ACK of a text DM (decoded `TEXT_MESSAGE_APP` or `TEXT_MESSAGE_COMPRESSED_APP`, to us, want_ack set; a reply_id does not change it) is itself sent with want_ack and the usual response hop limit; it is retried like any want_ack unicast (5 attempts); the ACK of that ACK is the hop-0 ACK without want_ack; any other port keeps the plain ACK | `handle_decoded`, `send_ack_nak`, `send_internal` | `src/mesh/ReliableRouter.cpp:131-141` (the branch), `:318-345` (`shouldSuccessAckWithWantAck`), `:38-47` (retry bookkeeping), `src/modules/RoutingModule.cpp:50-62` (`ackWantsAck`), `src/mesh/NextHopRouter.h:115` (5 attempts) | no; header values captured from two stock 2.7.26 nodes (`test_ack_wants_ack`) |
| NAK NO_CHANNEL (or PKI_UNKNOWN_PUBKEY) for a want_ack packet to us we cannot read | `mc_router_rx` | `src/mesh/ReliableRouter.cpp:155-163` | |
| NodeInfo want_response is answered at most every 30 minutes and only below 40 % channel use | `maybe_reply_nodeinfo` | `src/modules/NodeInfoModule.cpp:143-170`, `src/airtime.h:230` | |
| node list: last heard, SNR, RSSI, hops away = hop_start - hop_limit | `mc_nodes_heard` | `src/mesh/NodeDB.cpp` (updateFrom) | |

## 6. Region, preset, airtime, transmit budget

| Rule | mesh_core | Firmware | Run |
|---|---|---|---|
| EU868: 869.4 to 869.65 MHz, duty cycle 10 %, 27 dBm | `mc_region_eu868` | `src/mesh/RadioInterface.cpp:154` | yes |
| EU868 presets: LongFast, LongSlow, MediumSlow, MediumFast, ShortSlow, ShortFast, LongModerate | `mc_preset_modem` | `src/mesh/RadioInterface.cpp:49-51` | |
| LongFast: 250 kHz, SF 11, CR 4/5 | `mc_preset_modem` | `src/mesh/MeshRadio.h:216-300` (`:295`) | yes |
| preamble 16 symbols, sync word 0x2B | `mc_region.h` | `src/mesh/RadioInterface.h:112`, `src/mesh/RadioLibInterface.h:141` | yes |
| low data rate optimisation when a symbol lasts 16 ms or more | `mc_preset_modem` | `src/mesh/RadioLibInterface.h:131` | |
| slots = round(band / (spacing + 2 padding + bw)); slot = djb2(name) % slots + 1, empty name = preset name; centre = start + bw/2 + padding + (slot - 1) * width | `mc_slot_*`, `mc_djb2` | `src/mesh/RadioInterface.cpp:1151-1160`, `:1439-1476`, `:1538-1553` | yes |
| time on air: SX126x datasheet 6.1.4, in microseconds, truncated to ms | `mc_airtime_us/ms` | `src/mesh/RadioLibInterface.h:569-626` (RadioLib `SX126x::calculateTimeOnAir`), `src/mesh/RadioInterface.cpp:837-853` | yes (both) |
| own transmit time in 60 one-minute buckets (rolling hour), logged when a frame went out | `mc_airtime.c` | `src/airtime.cpp:35-53`, `:65-137`, `:215-226`, `src/mesh/RadioLibInterface.cpp:860-868` | |
| a send (own, relay or retransmission) is checked against the duty cycle before it is queued; **stricter than stock**: refused when its airtime, plus the airtime of frames already queued, would take the hour's share above the duty cycle (stock refuses only while the share already used is above it) | `mc_airtime_budget`, `budget_allows` | `src/mesh/Router.cpp:570-597`, `src/mesh/Router.h:137-140`, `src/mesh/RadioInterface.cpp:806-818` | |
| channel utilisation: six 10 s buckets | `mc_airtime_channel_util` | `src/airtime.cpp:162-170` | |

## Differences from stock, on purpose

| Topic | Stock | mesh_core | Why |
|---|---|---|---|
| transmit budget | a frame is refused only while the hour's share already used is above the duty cycle (`Router.h:139`), so the last frame let through may end above it (by up to one frame, 2.2 s on LongFast) | a frame is refused when its own airtime, plus the airtime of frames already queued, would take the share above the duty cycle; no frame ever crosses it | we drive the radio ourselves and are responsible for EU868 compliance (869.40-869.65 MHz: at most 10 % per hour) |
| answer to a repeated duplicate that the original refused | 2.8.3 replays the NAK it recorded for the refused request (`Router::refusalFor`, `src/mesh/Router.cpp:434-463`, used at `NextHopRouter.cpp:173`); 2.7.26 always sends the ACK | always the hop-0 ACK; mesh_core records no refusals (a packet it cannot read gets its NAK once, from the receive path) | no refusing modules here; the NAK for an unreadable packet is not repeated |
| events for the ACK of an ACK | the routing packet reaches the phone like any other | the retries of our ACK and the ACK of that ACK raise no `MC_EVT_DELIVERED` or `MC_EVT_FAILED`; those events stay for the application's own packets | an application tracks its own ids; the internal bookkeeping would only add noise |
| OK to MQTT | user setting, often on | off unless the host turns it on | privacy default |
| User.macaddr in NodeInfo | the device MAC | zero | no hardware identifier on air |
| minutes until a send is allowed again | `getSilentMinutes` walks the ring as if the index were an age (the firmware notes this) | counts from the oldest minute | it is only shown to the user |
| relay of frames we cannot read | separate small seen-set, kept out of the history | same history as decoded frames | simpler; dedup and hop limit behave the same |
| CW for an SNR far outside -20..10 dB | unclamped shift | clamped to 0..15 | defined behaviour |

## Not implemented in this run

Learned next-hop routing (all sends flood, as stock does until a route is learned), XEdDSA signatures (stock accepts unsigned packets unless set to Strict), ACK proofs (advisory in stock), key verification, store and forward, MQTT, positions, telemetry, traceroute, admin messages, ROUTER roles.
