#!/usr/bin/env python3
"""Run the rime-js benchmark and compare it with the checked-in baseline.

The benchmark binary is built with -DRIME_JS_BUILD_BENCHMARKS=ON. Each case
runs in its own process so that the resident-set delta belongs to that case.

Examples:
    python3 tools/run-benchmark.py --binary /path/to/rime-js-benchmark
    python3 tools/run-benchmark.py --binary ... --check
"""

from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
from pathlib import Path

DEFAULT_BASELINE = Path(__file__).resolve().parent.parent / "benchmark" / "baseline.json"

# Latency cases need a loop; the rest measure construction only.
REPEAT = {
    "filter/sort_by_pinyin": 500,
    "filter/identity": 500,
    "filter/aux_lookup": 500,
    "translator/date": 500,
    "translator/native_query": 500,
    "translator/native_query_limited": 500,
    "translator/native_query_lazy": 500,
}

CASES = [
    "runtime",
    "load/sort_by_pinyin",
    "filter/sort_by_pinyin",
    "filter/identity",
    "filter/aux_lookup",
    "translator/date",
    "translator/native_query",
    "translator/native_query_limited",
    "translator/native_query_lazy",
]


def run_case(binary: Path, case: str, env: dict[str, str]) -> dict:
    command = [str(binary), "--case", case]
    if case in REPEAT:
        command += ["--repeat", str(REPEAT[case])]
    process = subprocess.run(command, capture_output=True, text=True, env=env)
    if process.returncode != 0:
        raise SystemExit(
            f"{case} failed with {process.returncode}:\n{process.stderr.strip()}"
        )
    try:
        return json.loads(process.stdout.strip())
    except json.JSONDecodeError as error:
        raise SystemExit(f"{case} did not print JSON: {error}\n{process.stdout}")


def check(results: dict[str, dict], baseline: dict) -> bool:
    ok = True
    print(f"\n{'case':<24} {'metric':<18} {'value':>10} {'budget':>10}  result")
    print("-" * 78)
    for case, expected in baseline["cases"].items():
        result = results.get(case)
        if result is None:
            print(f"{case:<24} {'(missing)':<18} {'':>10} {'':>10}  FAIL")
            ok = False
            continue
        for metric, budget in expected.get("budget", {}).items():
            value = result.get(metric)
            if value is None:
                print(f"{case:<24} {metric:<18} {'missing':>10} {budget:>10}  FAIL")
                ok = False
                continue
            passed = value <= budget
            ok = ok and passed
            print(
                f"{case:<24} {metric:<18} {value:>10.2f} {budget:>10.2f}"
                f"  {'PASS' if passed else 'FAIL'}"
            )
    return ok


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--binary",
        type=Path,
        default=Path("build/plugins/js-plugin/benchmark/rime-js-benchmark"),
        help="path to rime-js-benchmark",
    )
    parser.add_argument(
        "--baseline",
        type=Path,
        default=DEFAULT_BASELINE,
        help="baseline JSON to compare against",
    )
    parser.add_argument("--check", action="store_true", help="fail on a budget")
    parser.add_argument("--out", type=Path, help="write the measured results here")
    args = parser.parse_args()

    binary = args.binary
    if not binary.is_file():
        raise SystemExit(
            f"{binary} not found; build with -DRIME_JS_BUILD_BENCHMARKS=ON "
            "or pass --binary"
        )

    env = os.environ.copy()

    results: dict[str, dict] = {}
    for case in CASES:
        result = run_case(binary, case, env)
        results[case] = result
        print(json.dumps(result, ensure_ascii=False))

    if args.out:
        args.out.write_text(json.dumps(results, indent=2), encoding="utf-8")
        print(f"wrote {args.out}")

    if not args.check:
        return 0
    if not args.baseline.is_file():
        raise SystemExit(f"baseline not found: {args.baseline}")
    baseline = json.loads(args.baseline.read_text(encoding="utf-8"))
    return 0 if check(results, baseline) else 1


if __name__ == "__main__":
    sys.exit(main())