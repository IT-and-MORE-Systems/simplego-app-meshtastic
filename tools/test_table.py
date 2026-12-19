#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (c) 2026 IT and More Systems (SimpleGo)
"""Turn the TABLE lines of mesh_core_tests' output into a Markdown table.

Usage: python tools/test_table.py <test output file> [--short]
--short folds the per-key channel rows into one row each for keys and hashes.
"""
import sys


def main():
    rows = []
    for line in open(sys.argv[1], encoding="utf-8", errors="replace"):
        if line.startswith("TABLE|"):
            _, name, exp, ours, res = line.rstrip("\n").split("|", 4)
            rows.append((name, exp, ours, res))
    short = "--short" in sys.argv
    print("| Test | Expected (reference) | Ours | Result |")
    print("|---|---|---|---|")
    groups = {}
    for name, exp, ours, res in rows:
        if short and (name.startswith("channel key ") or name.startswith("channel hash ") or name.startswith("djb2")):
            key = name.split(" ")[0] + " " + name.split(" ")[1] if not name.startswith("djb2") else "djb2"
            g = groups.setdefault(key, [0, 0])
            g[0] += 1
            g[1] += res == "PASS"
            continue

        def cut(s):
            return s if len(s) <= 48 else s[:22] + "..." + s[-22:]

        print(f"| {name} | `{cut(exp)}` | `{cut(ours)}` | {res} |")
    for key, (n, ok) in groups.items():
        print(f"| {key} ({n} cases) | {n} values | {ok} equal | {'PASS' if ok == n else 'FAIL'} |")
    total = len(rows)
    passed = sum(1 for r in rows if r[3] == "PASS")
    print(f"\n{passed} of {total} known-answer checks pass.")


if __name__ == "__main__":
    main()
