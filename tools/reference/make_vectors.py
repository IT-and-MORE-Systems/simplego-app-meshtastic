#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (c) 2026 IT and More Systems (SimpleGo)
"""Produce tests/vectors/reference_vectors.{json,h} from the stock Meshtastic references.

Sources of the expected values (never our own code):
  * the official `meshtastic` Python package: Data/User/Routing protobuf encodings, channel hash;
  * the pinned firmware's own code compiled on the PC (harness.cpp with pieces from extract.py and the
    firmware files CryptoEngine.cpp and aes-ccm.cpp unchanged): channel keys and hashes, AES-CTR and
    AES-CCM channel encryption, PKI direct messages, header encode/decode, preset, slot, slot time,
    contention window, the firmware's airtime formula;
  * RadioLib at the firmware's pinned commit: SX126x time on air (harness_radiolib.cpp);
  * the firmware's published unit-test vector test_PKC (a real stock PKI packet).

Usage (needs git, a C++17 compiler, and a Python with `meshtastic`, `nanopb` and `cryptography`):
  python make_vectors.py --work <scratch folder> [--cxx g++]
The work folder receives the fetched sources and the builds; only tests/vectors/ in this repository
is written.
"""
import argparse
import glob
import json
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))

PINS = {
    "firmware": ("https://github.com/meshtastic/firmware.git", "v2.8.3.65961e2", "65961e2cd524f1746e855357c1991a9d3f639892"),
    "protobufs": ("https://github.com/meshtastic/protobufs.git", "v2.8.3", "62b09edf40711fd7bd17804b2fa62ba327fcea60"),
    "crypto": ("https://github.com/meshtastic/Crypto.git", None, "9ceb213b3967246ade4394a8ba8895dddffb4366"),
    "radiolib": ("https://github.com/jgromes/RadioLib.git", None, "5878f990bdb4c95c75494a21562c0c5a49659c6f"),
    "nanopb": ("https://github.com/nanopb/nanopb.git", "0.4.9.3", "93550bb52a6216a7396d0a168a42b3a88223d811"),
}


def run(cmd, cwd=None, capture=False):
    print("+", " ".join(cmd), file=sys.stderr)
    r = subprocess.run(cmd, cwd=cwd, check=True, text=True, stdout=subprocess.PIPE if capture else None)
    return r.stdout


def fetch(work, name):
    url, tag, commit = PINS[name]
    dest = os.path.join(work, name)
    if not os.path.isdir(os.path.join(dest, ".git")):
        os.makedirs(dest, exist_ok=True)
        run(["git", "init", "-q"], cwd=dest)
        run(["git", "remote", "add", "origin", url], cwd=dest)
        run(["git", "fetch", "-q", "--depth", "1", "origin", commit], cwd=dest)
        run(["git", "checkout", "-q", "FETCH_HEAD"], cwd=dest)
    head = run(["git", "rev-parse", "HEAD"], cwd=dest, capture=True).strip()
    if head != commit:
        raise SystemExit(f"{name}: checkout is at {head}, expected {commit}")
    return dest


def h2b(s):
    return bytes.fromhex(s)


def c_bytes(b):
    return "{" + ", ".join(f"0x{x:02x}" for x in b) + "}" if b else "{0}"


def c_str(s):
    return json.dumps(s)


def build_payloads(inputs):
    """Protobuf payloads from the official meshtastic Python package."""
    from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey
    from meshtastic.protobuf import mesh_pb2, portnums_pb2
    import meshtastic

    pub = {}
    for k, v in inputs["x25519_private"].items():
        pub[k] = X25519PrivateKey.from_private_bytes(h2b(v["hex"])).public_key().public_bytes_raw()
    ids = [int(x, 16) for x in inputs["packet_ids"]]
    node_a = int(inputs["nodes"]["a"], 16)

    out = []

    def add(label, data, fields):
        out.append({"label": label, "hex": data.SerializeToString().hex(), "fields": fields})

    for key in ("short", "long"):
        d = mesh_pb2.Data(portnum=portnums_pb2.TEXT_MESSAGE_APP, payload=inputs["texts"][key].encode(), bitfield=0)
        add("text_" + key, d, {"portnum": 1, "payload_utf8": inputs["texts"][key], "bitfield": 0})
    thumbs = "\U0001F44D"
    d = mesh_pb2.Data(portnum=portnums_pb2.TEXT_MESSAGE_APP, payload=thumbs.encode(), reply_id=ids[2], emoji=1, bitfield=0)
    add("reaction", d, {"portnum": 1, "payload_utf8": thumbs, "reply_id": ids[2], "emoji": 1, "bitfield": 0})
    user = mesh_pb2.User(id=f"!{node_a:08x}", long_name="SimpleGo Test A", short_name="SGA",
                         hw_model=mesh_pb2.HardwareModel.PRIVATE_HW, role=0, public_key=pub["a"])
    d = mesh_pb2.Data(portnum=portnums_pb2.NODEINFO_APP, payload=user.SerializeToString(), want_response=True, bitfield=2)
    add("nodeinfo", d, {"portnum": 4, "want_response": 1, "bitfield": 2, "user_id": user.id, "long_name": user.long_name,
                        "short_name": user.short_name, "hw_model": int(user.hw_model), "public_key": pub["a"].hex(),
                        "user_hex": user.SerializeToString().hex()})
    r = mesh_pb2.Routing()
    r.error_reason = mesh_pb2.Routing.Error.NONE
    d = mesh_pb2.Data(portnum=portnums_pb2.ROUTING_APP, payload=r.SerializeToString(), request_id=ids[0], bitfield=0)
    add("ack", d, {"portnum": 5, "request_id": ids[0], "error_reason": 0, "routing_hex": r.SerializeToString().hex(),
                   "bitfield": 0})
    r = mesh_pb2.Routing()
    r.error_reason = mesh_pb2.Routing.Error.NO_CHANNEL
    d = mesh_pb2.Data(portnum=portnums_pb2.ROUTING_APP, payload=r.SerializeToString(), request_id=ids[1], bitfield=0)
    add("nak_no_channel", d, {"portnum": 5, "request_id": ids[1], "error_reason": int(r.error_reason),
                              "routing_hex": r.SerializeToString().hex(), "bitfield": 0})

    from meshtastic.util import generate_channel_hash
    hashes = []
    for kname, kv in inputs["channel_keys"].items():
        for name in inputs["channel_names"]:
            hashed = name if name else "LongFast"
            hashes.append({"key_label": kname, "name": name, "hashed_name": hashed,
                           "hash": generate_channel_hash(hashed, h2b(kv["hex"]))})
    return out, hashes, pub, meshtastic.__version__ if hasattr(meshtastic, "__version__") else None


def published_pki_vector(fw):
    """The stock PKI packet from the firmware's own unit test (test/test_crypto/test_main.cpp, test_PKC)."""
    path = os.path.join(fw, "test", "test_crypto", "test_main.cpp")
    lines = open(path, encoding="utf-8").read().split("\n")
    start = next(i for i, l in enumerate(lines) if l.startswith("void test_PKC(void)"))
    end = next(i for i in range(start, len(lines)) if lines[i] == "}")
    body = "\n".join(lines[start:end + 1])
    hx = dict(re.findall(r"HexToBytes\(([A-Za-z_.]+?)(?:\.bytes)?, \"([0-9a-f]+)\"\);", body))
    num = dict(re.findall(r"uint(?:32|64)_t (\w+) = (0x[0-9a-f]+);", body))
    return {
        "kind": "published_pki",
        "source": f"firmware test/test_crypto/test_main.cpp:{start + 1}-{end + 1} (test_PKC)",
        "sender_public": hx["public_key"],
        "recipient_private": hx["private_key"],
        "shared_key_prefix": hx["expected_shared"],
        "plain": hx["expected_decrypted"],
        "frame": hx["radioBytes"],
        "nonce13": hx["expected_nonce"],
        "from": int(num["fromNode"], 16),
        "id": int(num["packetNum"], 16),
    }


def write_inputs_header(path, inputs, payloads, pub, eu):
    pl = {p["label"]: h2b(p["hex"]) for p in payloads}
    ids = [int(x, 16) for x in inputs["packet_ids"]]
    extra = [int(x, 16) for x in inputs["extra_nonces"]]
    a, b = int(inputs["nodes"]["a"], 16), int(inputs["nodes"]["b"], 16)
    keys = {k: h2b(v["hex"]) for k, v in inputs["channel_keys"].items()}
    priv = {k: h2b(v["hex"]) for k, v in inputs["x25519_private"].items()}
    L = ["// Generated by make_vectors.py. Inputs for the reference harness.", "#pragma once", "#include <cstdint>",
         "#include <cstddef>"]
    L.append(f"#define EU868_FREQ_START {float(eu['start'])!r}f\n#define EU868_FREQ_END {float(eu['end'])!r}f")
    L.append(f"#define EU868_SPACING {float(eu['spacing'])!r}f\n#define EU868_PADDING {float(eu['padding'])!r}f")
    L.append("struct ChannelCase { const char *key_label; const char *name; const char *hashed_name; uint8_t psk[32]; size_t psk_len; };")
    L.append("static const ChannelCase kChannelCases[] = {")
    for kname, kb in keys.items():
        for name in inputs["channel_names"]:
            L.append(f"  {{{c_str(kname)}, {c_str(name)}, {c_str(name or 'LongFast')}, {c_bytes(kb)}, {len(kb)}}},")
    L.append("};")
    L.append("struct CryptCase { const char *label; uint8_t psk[32]; size_t psk_len; uint32_t from, to, id; uint8_t plain[256]; size_t plain_len; };")
    crypt = [
        ("text_short/default", keys["default_short"], a, 0xFFFFFFFF, ids[0], pl["text_short"]),
        ("text_long/default", keys["default_short"], a, 0xFFFFFFFF, ids[1], pl["text_long"]),
        ("reaction/test16", keys["test16"], b, 0xFFFFFFFF, ids[2], pl["reaction"]),
        ("nodeinfo/default", keys["default_short"], a, 0xFFFFFFFF, ids[3], pl["nodeinfo"]),
        ("text_long/test32", keys["test32"], b, a, ids[4], pl["text_long"]),
        ("ack/default_2", keys["default_short_2"], b, a, ids[5], pl["ack"]),
    ]
    L.append("static const CryptCase kCryptCases[] = {")
    for lab, k, f, t, i, p in crypt:
        L.append(f"  {{{c_str(lab)}, {c_bytes(k)}, {len(k)}, 0x{f:08x}u, 0x{t:08x}u, 0x{i:08x}u, {c_bytes(p)}, {len(p)}}},")
    L.append("};")
    L.append("struct PkiCase { const char *label; uint8_t sender_priv[32]; uint8_t recipient_priv[32]; uint32_t from, to, id, extra_nonce; uint8_t plain[256]; size_t plain_len; };")
    pki = [("a_to_b/text_short", priv["a"], priv["b"], a, b, ids[3], extra[0], pl["text_short"]),
           ("b_to_a/text_long", priv["b"], priv["a"], b, a, ids[4], extra[1], pl["text_long"])]
    L.append("static const PkiCase kPkiCases[] = {")
    for lab, sp, rp, f, t, i, e, p in pki:
        L.append(f"  {{{c_str(lab)}, {c_bytes(sp)}, {c_bytes(rp)}, 0x{f:08x}u, 0x{t:08x}u, 0x{i:08x}u, 0x{e:08x}u, {c_bytes(p)}, {len(p)}}},")
    L.append("};")
    L.append("struct HeaderCase { const char *label; uint32_t from, to, id; uint8_t channel, next_hop, relay_node, hop_limit, hop_start; bool want_ack, via_mqtt; uint8_t payload[8]; size_t payload_len; };")
    hdr = [
        ("broadcast_hop3", a, 0xFFFFFFFF, ids[0], 8, 0, 0x2b, 3, 3, False, False),
        ("dm_want_ack", b, a, ids[1], 0, 0, 0xe6, 3, 3, True, False),
        ("relayed_hop1_of_7", a, b, ids[2], 0x55, 0xe6, 0x13, 1, 7, True, True),
        ("legacy_no_hop_start", b, 0xFFFFFFFF, ids[3], 8, 0x12, 0x34, 2, 0, False, False),
        ("zero_hops_left", a, 0xFFFFFFFF, ids[4], 0xff, 0, 0x2b, 0, 5, False, False),
    ]
    L.append("static const HeaderCase kHeaderCases[] = {")
    for lab, f, t, i, ch, nh, rn, hl, hs, wa, vm in hdr:
        L.append(f"  {{{c_str(lab)}, 0x{f:08x}u, 0x{t:08x}u, 0x{i:08x}u, {ch}, {nh}, {rn}, {hl}, {hs}, {str(wa).lower()}, {str(vm).lower()}, {{0xde, 0xad, 0xbe, 0xef}}, 4}},")
    L.append("};")
    L.append("struct PayloadCase { const char *label; uint8_t bytes[256]; size_t len; };")
    L.append("static const PayloadCase kPayloadCases[] = {")
    for p in payloads:
        b = h2b(p["hex"])
        L.append(f"  {{{c_str(p['label'])}, {c_bytes(b)}, {len(b)}}},")
    L.append("};")
    names = [n or "LongFast" for n in inputs["channel_names"]]
    L.append("static const char *const kSlotNames[] = {" + ", ".join(c_str(n) for n in names) + "};")
    L.append("static const unsigned kAirtimeLengths[] = {" + ", ".join(str(x) for x in inputs["airtime_payload_lengths"]) +
             ", 16, 255};")
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(L) + "\n")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--work", required=True)
    ap.add_argument("--cxx", default="g++")
    args = ap.parse_args()
    work = os.path.abspath(args.work)
    os.makedirs(work, exist_ok=True)
    src = {n: fetch(work, n) for n in PINS}
    build = os.path.join(work, "build")
    if os.path.isdir(build):
        shutil.rmtree(build)
    os.makedirs(os.path.join(build, "gen"))

    inputs = json.load(open(os.path.join(HERE, "inputs.json"), encoding="utf-8"))

    # nanopb types for the firmware files (the firmware generates the same with nanopb 0.4.9).
    protos = ["mesh", "portnums", "channel", "config", "module_config", "atak", "device_ui", "telemetry", "xmodem",
              "field_metadata", "deviceonly", "localonly"]
    run([sys.executable, "-m", "nanopb.generator.nanopb_generator", "-q", "-S", ".cpp", "-I", ".", "-D", os.path.join(build, "gen")] +
        [f"meshtastic/{p}.proto" for p in protos], cwd=src["protobufs"])
    run([sys.executable, os.path.join(HERE, "extract.py"), src["firmware"], build])
    fwdata = json.load(open(os.path.join(build, "fw_data.json"), encoding="utf-8"))
    m = re.match(r"RDEF\(EU_868, ([0-9.]+)f, ([0-9.]+)f, ([0-9.]+), ([0-9]+),", fwdata["eu868_row"])
    pm = re.match(r"const RegionProfile PROFILE_EU868 = \{PRESETS_EU_868, ([0-9.]+), ([0-9.]+),", fwdata["eu868_profile"])
    eu = {"start": m.group(1), "end": m.group(2), "duty_cycle": float(m.group(3)), "power_limit": int(m.group(4)),
          "spacing": pm.group(1), "padding": pm.group(2)}

    payloads, py_hashes, pub, py_version = build_payloads(inputs)
    write_inputs_header(os.path.join(build, "harness_inputs.h"), inputs, payloads, pub, eu)

    # Firmware files used unchanged.
    fwcopy = os.path.join(build, "fw_src")
    os.makedirs(fwcopy)
    for rel in ["src/mesh/CryptoEngine.cpp", "src/mesh/CryptoEngine.h", "src/mesh/aes-ccm.cpp", "src/mesh/aes-ccm.h",
                "src/mesh/HardwareRNG.h"]:
        shutil.copy(os.path.join(src["firmware"], rel), fwcopy)

    crypto_srcs = [os.path.join(src["crypto"], f) for f in ["AES128.cpp", "AES256.cpp", "AESCommon.cpp", "BlockCipher.cpp",
                   "Cipher.cpp", "CTR.cpp", "Curve25519.cpp", "BigNumberUtil.cpp", "Crypto.cpp", "SHA256.cpp", "Hash.cpp"]]
    nanopb_srcs = [os.path.join(src["nanopb"], f) for f in ["pb_common.c", "pb_encode.c", "pb_decode.c"]]
    gen_srcs = sorted(glob.glob(os.path.join(build, "gen", "meshtastic", "*.pb.cpp")))
    exe = os.path.join(build, "harness.exe")
    common = ["-O1", "-w", "-DPIO_UNIT_TESTING", "-DMESHTASTIC_EXCLUDE_XEDDSA=1", "-DMESHTASTIC_EXCLUDE_PKI=0",
              "-DMESHTASTIC_EXCLUDE_PKI_KEYGEN=0", "-I", build, "-I", os.path.join(HERE, "stubs"), "-I", fwcopy,
              "-I", src["crypto"], "-I", os.path.join(build, "gen"), "-I", src["nanopb"]]
    objs = []
    for c in nanopb_srcs + gen_srcs:
        o = os.path.join(build, os.path.basename(c) + ".o")
        compiler = [args.cxx, "-std=gnu++17"] if c.endswith(".cpp") else ["gcc"]
        run(compiler + ["-c", "-O1", "-w", "-I", src["nanopb"], "-I", os.path.join(build, "gen"), c, "-o", o])
        objs.append(o)
    run([args.cxx, "-std=gnu++17"] + common + [os.path.join(HERE, "harness.cpp"), os.path.join(fwcopy, "CryptoEngine.cpp"),
        os.path.join(fwcopy, "aes-ccm.cpp")] + crypto_srcs + objs + ["-o", exe])
    fw_items = json.loads(run([exe], capture=True))

    rl_srcs = [p for p in glob.glob(os.path.join(src["radiolib"], "src", "**", "*.cpp"), recursive=True)
               if os.sep + "hal" + os.sep not in p and "/hal/" not in p]
    rl_exe = os.path.join(build, "harness_radiolib.exe")
    run([args.cxx, "-std=gnu++17", "-O1", "-w", "-I", os.path.join(src["radiolib"], "src"), "-I", build,
         os.path.join(HERE, "harness_radiolib.cpp")] + rl_srcs + ["-o", rl_exe])
    rl_items = json.loads(run([rl_exe], capture=True))

    # Cross-check the two channel-hash references against each other.
    fw_hash = {(i["key_label"], i["name"]): i["hash"] for i in fw_items if i["kind"] == "channel" and not i["aead"]}
    for h in py_hashes:
        if fw_hash[(h["key_label"], h["name"])] != h["hash"]:
            raise SystemExit(f"channel hash disagreement firmware vs python: {h}")
    # The firmware's public keys must equal the ones the payload encoder used (cryptography).
    for i in fw_items:
        if i["kind"] == "pki" and i["case"].startswith("a_to_b") and i["sender_public"] != pub["a"].hex():
            raise SystemExit("public key disagreement firmware vs cryptography")

    items = []
    for p in payloads:
        items.append({"kind": "payload", "source": "meshtastic python package", **p})
    for h in py_hashes:
        items.append({"kind": "channel_hash_python", "source": "meshtastic.util.generate_channel_hash", **h})
    for i in fw_items:
        i["source"] = "firmware code on PC (harness.cpp)"
        items.append(i)
    for i in rl_items:
        i["source"] = "RadioLib SX126x::calculateTimeOnAir (firmware's pinned commit)"
        items.append(i)
    items.append(published_pki_vector(src["firmware"]))
    items.append({"kind": "region", "source": "firmware src/mesh/RadioInterface.cpp EU_868 row", "region": "EU_868",
                  "freq_start": float(eu["start"]), "freq_end": float(eu["end"]), "duty_cycle_percent": eu["duty_cycle"],
                  "power_limit_dbm": eu["power_limit"]})

    doc = {
        "generated_by": "tools/reference/make_vectors.py",
        "key_notice": "Every key in this file is the published Meshtastic default channel key or one of its published short forms, a key from the firmware's published unit test test_PKC, a test key generated for this repository (tools/reference/inputs.json, marked there), or a value derived from those. None is used on air.",
        "pins": {k: {"url": v[0], "tag": v[1], "commit": v[2]} for k, v in PINS.items()},
        "meshtastic_python": py_version,
        "inputs": "tools/reference/inputs.json",
        "firmware_pieces": fwdata["pieces"],
        "items": items,
    }
    vec_dir = os.path.join(REPO, "tests", "vectors")
    os.makedirs(vec_dir, exist_ok=True)
    with open(os.path.join(vec_dir, "reference_vectors.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(doc, f, indent=1, ensure_ascii=False)
        f.write("\n")
    write_c_header(os.path.join(vec_dir, "reference_vectors.h"), items, inputs)
    print(f"wrote {len(items)} vectors", file=sys.stderr)


def write_c_header(path, items, inputs):
    L = ["/* Generated by tools/reference/make_vectors.py from the stock Meshtastic references. Do not edit.",
         " * Every key below is a published Meshtastic value or a generated test key (tools/reference/inputs.json). */",
         "#ifndef REFERENCE_VECTORS_H", "#define REFERENCE_VECTORS_H", "#include <stdint.h>", ""]

    def table(kind, ctype, fields, rows):
        cname = lambda n: "label" if n == "case" else n  # `case` is a C keyword
        L.append(f"typedef struct {{ {' '.join(f'{t} {cname(n)};' for n, t in fields)} }} {ctype};")
        L.append(f"static const {ctype} REF_{kind.upper()}[] = {{")
        for r in rows:
            vals = []
            for n, t in fields:
                v = r[n]
                if t == "const char *":
                    vals.append(json.dumps(v, ensure_ascii=True))
                elif t == "double":
                    vals.append(repr(float(v)))
                else:
                    vals.append(f"{int(v)}u")
            L.append("  {" + ", ".join(vals) + "},")
        L.append("};")
        L.append(f"#define REF_{kind.upper()}_COUNT (sizeof(REF_{kind.upper()}) / sizeof(REF_{kind.upper()}[0]))")
        L.append("")

    def of(kind):
        return [i for i in items if i["kind"] == kind]

    S, U, D = "const char *", "uint32_t", "double"
    pl = of("payload")
    for p in pl:
        p["bitfield"] = p["fields"].get("bitfield", 0)
        p["portnum"] = p["fields"]["portnum"]
    table("payload", "ref_payload_t", [("label", S), ("hex", S), ("portnum", U), ("bitfield", U)], pl)
    table("payload_fw", "ref_payload_fw_t", [("label", S), ("hex", S)], of("payload_fw"))
    table("channel", "ref_channel_t", [("key_label", S), ("name", S), ("hashed_name", S), ("aead", U), ("psk", S),
                                       ("expanded_key", S), ("hash", U)], of("channel"))
    table("channel_ctr", "ref_crypt_t", [("case", S), ("key", S), ("from", U), ("id", U), ("plain", S), ("cipher", S)],
          of("channel_ctr"))
    table("channel_ccm", "ref_ccm_t", [("case", S), ("key", S), ("from", U), ("to", U), ("id", U), ("plain", S),
                                       ("cipher", S)], of("channel_ccm"))
    table("pki", "ref_pki_t", [("case", S), ("sender_private_clamped", S), ("sender_public", S),
                               ("recipient_private_clamped", S), ("recipient_public", S), ("shared_key", S), ("nonce13", S),
                               ("from", U), ("to", U), ("id", U), ("extra_nonce", U), ("plain", S), ("cipher", S)], of("pki"))
    table("published_pki", "ref_published_pki_t", [("sender_public", S), ("recipient_private", S),
                                                   ("shared_key_prefix", S), ("plain", S), ("frame", S), ("nonce13", S),
                                                   ("from", U), ("id", U)], of("published_pki"))
    table("header", "ref_header_t", [("case", S), ("from", U), ("to", U), ("id", U), ("channel", U), ("next_hop", U),
                                     ("relay_node", U), ("hop_limit", U), ("hop_start", U), ("want_ack", U),
                                     ("via_mqtt", U), ("frame", S), ("dec_next_hop", U), ("dec_relay_node", U)],
          of("header"))
    table("slot", "ref_slot_t", [("hashed_name", S), ("djb2", U), ("num_slots", U), ("slot", U), ("freq_mhz", D)], of("slot"))
    table("preset", "ref_preset_t", [("bw_khz", D), ("sf", U), ("cr", U), ("preamble", U), ("slot_time_ms", U)], of("preset"))
    table("airtime_sx126x", "ref_airtime_t", [("pl", U), ("us", U), ("ms", U)], of("airtime_radiolib_sx126x"))
    table("airtime_fw_formula", "ref_airtime_fw_t", [("pl", U), ("ms", U)], of("airtime_fw_formula"))
    table("cw", "ref_cw_t", [("snr", D), ("cw", U), ("worst_ms", U)], of("cw"))
    table("region", "ref_region_t", [("freq_start", D), ("freq_end", D), ("duty_cycle_percent", D),
                                     ("power_limit_dbm", U)], of("region"))
    L.append(f"#define REF_NODE_A 0x{int(inputs['nodes']['a'], 16):08x}u")
    L.append(f"#define REF_NODE_B 0x{int(inputs['nodes']['b'], 16):08x}u")
    for k, v in inputs["x25519_private"].items():
        L.append(f"#define REF_X25519_PRIVATE_{k.upper()} \"{v['hex']}\"")
    L.append("#endif")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(L) + "\n")


if __name__ == "__main__":
    main()
