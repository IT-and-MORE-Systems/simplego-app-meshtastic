#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (c) 2026 IT and More Systems (SimpleGo)
"""Pull single functions and definitions out of the pinned Meshtastic firmware, word for word.

The reference harness compiles these pieces on the PC so that the expected test values come from
the stock firmware's own code, not from ours. Nothing extracted here is written into the
repository: the output goes into the build folder given on the command line, together with a
JSON list of the source file and line range of every piece (used for docs/PROTOCOL.md).

Usage: extract.py <firmware checkout> <output folder>
"""
import json
import os
import sys


def read_lines(path):
    with open(path, encoding="utf-8") as f:
        return f.read().split("\n")


def find_line(lines, prefix, start=0):
    for i in range(start, len(lines)):
        if lines[i].startswith(prefix):
            return i
    raise SystemExit(f"marker not found: {prefix!r}")


def block_from(lines, first):
    """From line index `first` to the line holding the brace that closes the first opened one."""
    depth = 0
    opened = False
    for i in range(first, len(lines)):
        for ch in lines[i]:
            if ch == "{":
                depth += 1
                opened = True
            elif ch == "}":
                depth -= 1
        if opened and depth == 0:
            return first, i
    raise SystemExit("unbalanced braces")


def main():
    fw, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    pieces = []
    text = []

    def take(rel, start_prefix, end_prefix=None, label=None):
        path = os.path.join(fw, rel)
        lines = read_lines(path)
        first = find_line(lines, start_prefix)
        if end_prefix is None:
            first, last = block_from(lines, first)
        else:
            last = find_line(lines, end_prefix, first)
        pieces.append({"label": label or start_prefix.strip(), "file": rel, "first_line": first + 1, "last_line": last + 1})
        text.append(f"// ---- {rel}:{first + 1}-{last + 1} (verbatim) ----")
        text.extend(lines[first:last + 1])
        text.append("")
        return lines[first:last + 1]

    # Wire header layout and flag masks.
    take("src/mesh/RadioInterface.h", "#define MAX_LORA_PAYLOAD_LEN", "static_assert(MAX_RADIO_PAYLOAD_LEN", "PacketHeader")
    # Preset parameters.
    take("src/mesh/MeshRadio.h", "static inline void modemPresetToParams", None, "modemPresetToParams")
    header_part = list(text)
    text.clear()

    # Functions compiled into the harness's RadioInterface stand-in.
    take("src/mesh/RadioInterface.cpp", "uint32_t hash(const char *str)", None, "hash (frequency slot)")
    take("src/mesh/RadioInterface.cpp", "uint32_t RadioInterface::computeTimeOnAirMsec", None, "computeTimeOnAirMsec")
    take("src/mesh/RadioInterface.cpp", "uint8_t RadioInterface::getCWsize", None, "getCWsize")
    take("src/mesh/RadioInterface.cpp", "uint32_t RadioInterface::getTxDelayMsecWeightedWorst", None,
         "getTxDelayMsecWeightedWorst")
    take("src/mesh/RadioInterface.cpp", "uint32_t RadioInterface::computeSlotTimeMsec", None, "computeSlotTimeMsec")
    take("src/mesh/RadioInterface.cpp", "size_t RadioInterface::encodeRadioBuffer", None, "encodeRadioBuffer")
    take("src/mesh/Channels.cpp", "uint8_t xorHash(", None, "xorHash")
    take("src/mesh/Channels.cpp", "int16_t Channels::hashFor(", None, "Channels::hashFor")
    take("src/mesh/Channels.cpp", "CryptoKey Channels::getKey(", None, "Channels::getKey")
    cpp_part = list(text)
    text.clear()

    # Single statements placed into harness functions with the same variable names.
    rif = read_lines(os.path.join(fw, "src/mesh/RadioInterface.cpp"))
    stmts = {}
    for key, prefix in [
        ("slot_width", "    float freqSlotWidth = newRegion->profile->spacing"),
        ("num_slots", "    uint32_t numFreqSlots = round((newRegion->freqEnd"),
        ("freq", "        freq = newRegion->freqStart + (bw / 2000)"),
        ("slot_from_hash", "    return (hash(hashOf) % numFreqSlots) + 1;"),
    ]:
        i = find_line(rif, prefix)
        stmts[key] = rif[i]
        pieces.append({"label": key, "file": "src/mesh/RadioInterface.cpp", "first_line": i + 1, "last_line": i + 1})

    rli = read_lines(os.path.join(fw, "src/mesh/RadioLibInterface.cpp"))
    first = find_line(rli, "            mp->from = radioBuffer.header.from;")
    last = find_line(rli, "            mp->relay_node = mp->hop_start == 0", first)
    # Comments are dropped: inside a macro a trailing `// ... \` would swallow the next line.
    decode_lines = [l.split("//")[0].rstrip() for l in rli[first:last + 1]]
    decode_lines = [l for l in decode_lines if l.strip()]
    pieces.append({"label": "header decode", "file": "src/mesh/RadioLibInterface.cpp", "first_line": first + 1,
                   "last_line": last + 1})

    rlh = read_lines(os.path.join(fw, "src/mesh/RadioLibInterface.h"))
    i = find_line(rlh, "                         .ldrOptimize = (1 << sf) / bw >= 16}};")
    pieces.append({"label": "ldrOptimize rule", "file": "src/mesh/RadioLibInterface.h", "first_line": i + 1, "last_line": i + 1})
    i = find_line(rlh, "    const uint8_t syncWord = 0x2b;")
    pieces.append({"label": "sync word", "file": "src/mesh/RadioLibInterface.h", "first_line": i + 1, "last_line": i + 1})

    # Data, not code: the EU_868 region row and profile, the default key, the CTR counter width.
    ri = read_lines(os.path.join(fw, "src/mesh/RadioInterface.cpp"))
    i = find_line(ri, "    RDEF(EU_868,")
    pieces.append({"label": "EU_868 region row", "file": "src/mesh/RadioInterface.cpp", "first_line": i + 1, "last_line": i + 1})
    row = ri[i]
    j = find_line(ri, "const RegionProfile PROFILE_EU868 =")
    pieces.append({"label": "PROFILE_EU868", "file": "src/mesh/RadioInterface.cpp", "first_line": j + 1, "last_line": j + 1})
    prof = ri[j]
    ch = read_lines(os.path.join(fw, "src/mesh/Channels.h"))
    k = find_line(ch, "static const uint8_t defaultpsk[] =")
    _, kl = block_from(ch, k)
    pieces.append({"label": "defaultpsk", "file": "src/mesh/Channels.h", "first_line": k + 1, "last_line": kl + 1})
    psk_text = " ".join(ch[k:kl + 1])

    with open(os.path.join(out, "fw_extract.h"), "w", encoding="utf-8") as f:
        f.write("// Generated by tools/reference/extract.py from the pinned firmware. Not part of the repository.\n")
        f.write("#pragma once\n")
        f.write("\n".join(header_part))
        f.write("\n" + psk_text + "\n")
    with open(os.path.join(out, "fw_extract.inc"), "w", encoding="utf-8") as f:
        f.write("// Generated by tools/reference/extract.py from the pinned firmware. Not part of the repository.\n")
        f.write("\n".join(cpp_part))
    with open(os.path.join(out, "fw_stmts.inc"), "w", encoding="utf-8") as f:
        f.write("// Generated by tools/reference/extract.py. Single statements, used inside harness functions.\n")
        f.write("#define FW_SLOT_WIDTH_STMT " + stmts["slot_width"].strip() + "\n")
        f.write("#define FW_NUM_SLOTS_STMT " + stmts["num_slots"].strip() + "\n")
        f.write("#define FW_FREQ_STMT " + stmts["freq"].strip() + "\n")
        f.write("#define FW_SLOT_FROM_HASH_STMT " + stmts["slot_from_hash"].strip() + "\n")
        f.write("#define FW_HEADER_DECODE \\\n" + " \\\n".join(l.rstrip() for l in decode_lines) + "\n")
    with open(os.path.join(out, "fw_data.json"), "w", encoding="utf-8") as f:
        json.dump({"eu868_row": row.strip(), "eu868_profile": prof.strip(), "pieces": pieces}, f, indent=1)
    print(f"extracted {len(pieces)} pieces into {out}")


if __name__ == "__main__":
    main()
