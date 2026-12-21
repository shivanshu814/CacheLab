#!/usr/bin/env python3
"""Compares two CacheLab result sets case by case, as a markdown table.

usage: scripts/compare.py [--filter REGEX] [--all] BASE NEW

BASE and NEW are .jsonl files or directories (for example two variants, or two machines).
ratio is NEW / BASE ns per op. A change counts as significant when it exceeds three times the
larger robust CV of the two medians; with --all, unchanged cases are listed too.
"""

from __future__ import annotations

import argparse
import math
import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from cachelab_results import load  # noqa: E402


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--filter", default="", help="regex searched in experiment/case params")
    ap.add_argument("--all", action="store_true", help="also list cases without a significant change")
    ap.add_argument("base", type=pathlib.Path)
    ap.add_argument("new", type=pathlib.Path)
    args = ap.parse_args()

    base, new = load([args.base]), load([args.new])
    pattern = re.compile(args.filter)
    before = {r.key: r for r in base.results}
    rows, only_new = [], 0
    for r in new.results:
        if not pattern.search(r.label()):
            continue
        b = before.pop(r.key, None)
        if b is None:
            only_new += 1
            continue
        ratio = r.median / b.median if b.median > 0 else math.inf
        threshold = 3 * max(r.rcv, b.rcv)
        significant = abs(math.log(ratio)) > math.log1p(threshold) if ratio not in (0, math.inf) else True
        if significant or args.all:
            rows.append((r.label(), b.median, r.median, ratio, significant, b.noisy or r.noisy))
    only_base = sum(1 for k, r in before.items() if pattern.search(r.label()))

    def describe(run) -> str:
        e = run.env
        return f"{e.get('machine_id', '?')} {e.get('variant', '?')} ({e.get('git', '?')})"

    print(f"base: {describe(base)}  \nnew: {describe(new)}\n")
    print("| case | base ns/op | new ns/op | new / base | |")
    print("|---|---:|---:|---:|---|")
    for label, b, n, ratio, significant, noisy in sorted(rows, key=lambda row: row[3]):
        flag = ("faster" if ratio < 1 else "slower") if significant else ""
        if noisy:
            flag += " (noisy)"
        print(f"| {label} | {b:.4g} | {n:.4g} | {ratio:.2f}x | {flag.strip()} |")
    print(f"\n{len(rows)} rows; {only_base} cases only in base, {only_new} only in new")
    return 0


if __name__ == "__main__":
    sys.exit(main())
