#!/usr/bin/env python3
"""Draws one SVG line chart per case from CacheLab results; no dependencies beyond Python 3.9.

usage: scripts/plot.py [--out docs/img] [label=]path [[label=]path ...]

Each path is a .jsonl file or a directory searched recursively. With several labeled inputs
(for example one per build variant) their series share each chart. The x axis is the parameter
with the most distinct values; every other parameter, and the input label, splits series.
"""

from __future__ import annotations

import argparse
import html
import math
import pathlib
import sys
from collections import defaultdict

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from cachelab_results import Result, load  # noqa: E402

# Categorical slots in fixed order; validated for color-vision deficiency on a white surface.
PALETTE = ["#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac", "#008a17", "#6a4ce2", "#ec4647"]
TEXT, MUTED, GRID = "#191919", "#666666", "#e6e6e6"
W, H = 760, 420
LEFT, RIGHT, TOP, BOTTOM = 72, 190, 48, 56


def human(v: float) -> str:
    if v >= 1024 and float(v).is_integer() and int(v) & (int(v) - 1) == 0:
        for unit, size in (("G", 1 << 30), ("M", 1 << 20), ("K", 1 << 10)):
            if v >= size:
                return f"{v / size:g}{unit}"
    if v == 0:
        return "0"
    for unit, size in (("G", 1e9), ("M", 1e6), ("k", 1e3)):
        if abs(v) >= size * 10:
            return f"{v / size:g}{unit}"
    if abs(v) >= 100 or float(v).is_integer():
        return f"{v:,.0f}"
    return f"{v:.3g}"


class Axis:
    def __init__(self, values: list[float], lo_px: float, hi_px: float, base: int | None, zero: bool = False):
        self.lo_px, self.hi_px = lo_px, hi_px
        lo, hi = min(values), max(values)
        self.log = base is not None and lo > 0 and hi / lo >= (32 if base == 2 else 20)
        self.base = base or 10
        if self.log:
            self.lo, self.hi = math.log(lo, self.base), math.log(hi, self.base)
            if self.base == 10:
                self.lo, self.hi = math.floor(self.lo), math.ceil(self.hi)
        else:
            self.lo, self.hi = (min(0.0, lo) if zero else lo), hi
            step = self.nice_step()
            self.lo, self.hi = math.floor(self.lo / step) * step, math.ceil(self.hi / step) * step
        if self.hi == self.lo:
            self.hi = self.lo + 1

    def nice_step(self) -> float:
        span = (self.hi - self.lo) or abs(self.hi) or 1.0
        raw = span / 5
        mag = 10 ** math.floor(math.log10(raw))
        return next(m * mag for m in (1, 2, 2.5, 5, 10) if m * mag >= raw)

    def px(self, v: float) -> float:
        t = math.log(v, self.base) if self.log else v
        return self.lo_px + (t - self.lo) / (self.hi - self.lo) * (self.hi_px - self.lo_px)

    def ticks(self) -> list[float]:
        if self.log:
            first, last = math.ceil(self.lo - 1e-9), math.floor(self.hi + 1e-9)
            stride = max(1, math.ceil((last - first + 1) / 9))
            out = [self.base ** e for e in range(first, last + 1, stride)]
            if self.base == 10 and len(out) <= 3:
                out = sorted(v * m for v in out for m in (1, 2, 5) if self.lo <= math.log10(v * m) <= self.hi + 1e-9)
            return out
        step = self.nice_step()
        n = round((self.hi - self.lo) / step)
        return [self.lo + i * step for i in range(n + 1)]


def chart(title: str, subtitle: str, x_name: str, series: dict[str, list[tuple[float, Result]]]) -> str:
    xs = [x for pts in series.values() for x, _ in pts]
    ys = [r.median for pts in series.values() for _, r in pts]
    xa = Axis(xs, LEFT, W - RIGHT, base=2)
    ya = Axis(ys, H - BOTTOM, TOP, base=10, zero=True)
    o = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}" '
         f'font-family="-apple-system, Segoe UI, Helvetica, Arial, sans-serif" font-size="12">',
         f'<rect width="{W}" height="{H}" fill="#ffffff"/>',
         f'<text x="{LEFT}" y="22" font-size="15" font-weight="600" fill="{TEXT}">{html.escape(title)}</text>',
         f'<text x="{LEFT}" y="38" fill="{MUTED}">{html.escape(subtitle)}</text>']
    for t in ya.ticks():
        y = ya.px(t)
        o.append(f'<line x1="{LEFT}" x2="{W - RIGHT}" y1="{y:.1f}" y2="{y:.1f}" stroke="{GRID}"/>')
        o.append(f'<text x="{LEFT - 8}" y="{y + 4:.1f}" text-anchor="end" fill="{MUTED}">{human(t)}</text>')
    for t in xa.ticks():
        x = xa.px(t)
        o.append(f'<line x1="{x:.1f}" x2="{x:.1f}" y1="{H - BOTTOM}" y2="{H - BOTTOM + 4}" stroke="{MUTED}"/>')
        o.append(f'<text x="{x:.1f}" y="{H - BOTTOM + 18}" text-anchor="middle" fill="{MUTED}">{human(t)}</text>')
    o.append(f'<line x1="{LEFT}" x2="{W - RIGHT}" y1="{H - BOTTOM}" y2="{H - BOTTOM}" stroke="{MUTED}"/>')
    scale = " (log)" if xa.log else ""
    o.append(f'<text x="{(LEFT + W - RIGHT) / 2}" y="{H - 14}" text-anchor="middle" fill="{TEXT}">'
             f'{html.escape(x_name)}{scale}</text>')
    o.append(f'<text transform="translate(18 {(TOP + H - BOTTOM) / 2}) rotate(-90)" text-anchor="middle" '
             f'fill="{TEXT}">ns per op{" (log)" if ya.log else ""}</text>')

    names = list(series)
    ends: list[tuple[float, str, str]] = []
    for i, name in enumerate(names):
        color = PALETTE[i]
        pts = sorted(series[name], key=lambda p: p[0])
        path = " ".join(f"{'M' if j == 0 else 'L'}{xa.px(x):.1f},{ya.px(r.median):.1f}" for j, (x, r) in enumerate(pts))
        o.append(f'<path d="{path}" fill="none" stroke="{color}" stroke-width="2" stroke-linejoin="round"/>')
        for x, r in pts:
            hollow = r.noisy or not r.valid
            note = (" noisy" if r.noisy else "") + (" INVALID" if not r.valid else "")
            tip = html.escape(f"{name}  {x_name}={human(x)}: {r.median:.4g} ns/op, rcv {r.rcv:.1%}{note}")
            o.append(f'<circle cx="{xa.px(x):.1f}" cy="{ya.px(r.median):.1f}" r="4" '
                     f'fill="{"#ffffff" if hollow else color}" stroke="{color}" stroke-width="2"><title>{tip}</title></circle>')
        last_x, last_r = pts[-1]
        ends.append((ya.px(last_r.median), name, color))

    if len(names) > 1:
        lx = W - RIGHT + 16
        o.append(f'<text x="{lx}" y="{TOP + 4}" fill="{MUTED}">series</text>')
        for i, name in enumerate(names):
            y = TOP + 22 + i * 20
            o.append(f'<line x1="{lx}" x2="{lx + 18}" y1="{y - 4}" y2="{y - 4}" stroke="{PALETTE[i]}" stroke-width="2"/>')
            o.append(f'<text x="{lx + 24}" y="{y}" fill="{TEXT}">{html.escape(name)}</text>')
    o.append(f'<text x="{W - 8}" y="{H - 4}" text-anchor="end" font-size="10" fill="{MUTED}">'
             'hollow point: noisy or invalid sample</text>')
    o.append("</svg>")
    return "\n".join(o) + "\n"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", type=pathlib.Path, default=pathlib.Path("docs/img"))
    ap.add_argument("inputs", nargs="+")
    args = ap.parse_args()

    runs = []
    for spec in args.inputs:
        label, _, path = spec.rpartition("=")
        runs.append((label, load([pathlib.Path(path)])))
    machine = runs[0][1].env.get("machine_id", "unknown machine")

    cases: dict[tuple[str, str], list[tuple[str, Result]]] = defaultdict(list)
    for label, run in runs:
        for r in run.results:
            cases[(r.experiment, r.case)].append((label, r))

    written = 0
    for (exp, case), items in sorted(cases.items()):
        keys = list(items[0][1].params)
        distinct = {k: {r.params[k] for _, r in items} for k in keys}
        if not keys or max(len(v) for v in distinct.values()) < 2:
            continue
        x_name = max(keys, key=lambda k: len(distinct[k]))
        others = [k for k in keys if k != x_name and len(distinct[k]) > 1]
        groups: dict[str, dict[str, list[tuple[float, Result]]]] = defaultdict(lambda: defaultdict(list))
        for label, r in items:
            parts = ([label] if label else []) + [f"{k}={human(r.params[k])}" for k in others]
            # Beyond the palette, split by the first other parameter into separate charts.
            facet = ""
            if len(others) > 1 and len({tuple(r2.params[k] for k in others) for _, r2 in items}) * max(1, len(runs)) > len(PALETTE):
                facet = f"{others[0]}={human(r.params[others[0]])}"
                parts = [p for p in parts if p != facet]
            groups[facet][" ".join(parts) or case].append((float(r.params[x_name]), r))
        for facet, series in groups.items():
            if len(series) > len(PALETTE):
                print(f"skip {exp}/{case} {facet}: {len(series)} series exceed {len(PALETTE)} colors", file=sys.stderr)
                continue
            name = case.replace("/", "_") + (("_" + facet.replace("=", "")) if facet else "")
            path = args.out / exp / f"{name}.svg"
            path.parent.mkdir(parents=True, exist_ok=True)
            title = f"{exp}  {case}" + (f"  ({facet})" if facet else "")
            subtitle = f"median of reps, {machine}" + ("" if len(runs) == 1 else f", {len(runs)} inputs")
            path.write_text(chart(title, subtitle, x_name, series))
            written += 1
    print(f"wrote {written} charts to {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
