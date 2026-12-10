#!/usr/bin/env python3
"""M3.1 bench gate: compare core_bench --json results of a base and a head build.

usage: compare.py TOLERANCE BASE_DIR HEAD_DIR

Each dir holds one or more round-N.json files written by `core_bench --json`.
A scenario's number is its best (lowest) ms over the rounds, which filters out
a noisy neighbour on a shared runner. Prints a Markdown table and exits 1 when
a head scenario is more than TOLERANCE (0.10 = 10%) slower than base.
"""
import glob
import json
import os
import sys


def best(dirname):
    out = {}
    for path in sorted(glob.glob(os.path.join(dirname, "round-*.json"))):
        try:
            with open(path) as f:
                data = json.load(f)
        except (OSError, ValueError):
            continue
        for name, entry in data.get("scenarios", {}).items():
            ms = entry.get("ms")
            if ms is None:
                continue
            prev = out.get(name)
            if prev is None or ms < prev["ms"]:
                out[name] = entry
    return out


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    tolerance = float(sys.argv[1])
    base, head = best(sys.argv[2]), best(sys.argv[3])
    if not head:
        print("core_bench produced no results for the head build")
        return 1
    print("| Scenario | Base ms/tick | Head ms/tick | Change | |")
    print("|---|---|---|---|---|")
    failed = False
    for name in sorted(head):
        h = head[name]["ms"]
        b = base.get(name, {}).get("ms")
        if b is None or b <= 0:
            print(f"| {name} | (new) | {h:.3f} | | |")
            continue
        change = h / b - 1.0
        bad = change > tolerance
        failed = failed or bad
        mark = "REGRESSED" if bad else "ok"
        print(f"| {name} | {b:.3f} | {h:.3f} | {change * 100:+.1f}% | {mark} |")
    if not base:
        print("\nNo base numbers (the base build has no M3.1 scenarios): reporting only.")
    elif failed:
        print(f"\nA scenario is more than {tolerance * 100:.0f}% slower than the base."
              " Fix it, or explain in the PR why the baseline should change.")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
