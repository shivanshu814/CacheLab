"""Loading CacheLab JSON Lines results; shared by plot.py and compare.py."""

from __future__ import annotations

import json
import pathlib
from dataclasses import dataclass, field


@dataclass
class Result:
    experiment: str
    case: str
    params: dict[str, int]
    median: float
    rcv: float
    noisy: bool
    valid: bool
    counters: dict[str, float] = field(default_factory=dict)

    @property
    def key(self) -> tuple[str, str, tuple[tuple[str, int], ...]]:
        return self.experiment, self.case, tuple(self.params.items())

    def label(self) -> str:
        params = " ".join(f"{k}={v}" for k, v in self.params.items())
        return f"{self.experiment}/{self.case}" + (f" {params}" if params else "")


@dataclass
class Run:
    env: dict
    results: list[Result]


def load(paths: list[pathlib.Path]) -> Run:
    """Reads result files or directories of them (searched recursively for *.jsonl)."""
    files: list[pathlib.Path] = []
    for p in paths:
        files.extend(sorted(p.rglob("*.jsonl")) if p.is_dir() else [p])
    if not files:
        raise SystemExit(f"no .jsonl files in {', '.join(map(str, paths))}")
    env: dict = {}
    results: list[Result] = []
    for f in files:
        for lineno, line in enumerate(f.read_text().splitlines(), 1):
            if not line.strip():
                continue
            try:
                rec = json.loads(line)
            except json.JSONDecodeError as e:
                raise SystemExit(f"{f}:{lineno}: {e}") from e
            if rec.get("type") == "env":
                env = env or rec
            elif rec.get("type") == "result" and "ns_per_op" in rec:
                counters = rec.get("counters_per_op")
                results.append(Result(
                    experiment=rec["experiment"],
                    case=rec["case"],
                    params=dict(rec.get("params", {})),
                    median=float(rec["ns_per_op"]["median"]),
                    rcv=float(rec.get("rcv", 0.0)),
                    noisy=bool(rec.get("noisy", False)),
                    valid=rec.get("valid", True) is not False,
                    counters=counters if isinstance(counters, dict) else {},
                ))
    return Run(env, results)
