#!/usr/bin/env python3
"""Run the simulator and embed the verified results in an offline HTML page."""

import argparse
import json
import math
import os
from pathlib import Path
import shlex
import subprocess
import tempfile


DIRECTORY = Path(__file__).resolve().parent
OUTPUT = DIRECTORY.parent.parent / "gto-local.html"
MARKER = "__PREFLOP_DATA__"
RANKS = "AKQJT98765432"
OPEN_SIZES = {
    5: (30, 35, 40),
    6: (30, 40, 45),
    7: (35, 40, 50),
    8: (35, 45, 55),
    9: (40, 50, 60),
}


def hand_names():
    return [
        a + b + "s" if i < j else a + b if i == j else b + a + "o"
        for i, a in enumerate(RANKS)
        for j, b in enumerate(RANKS)
    ]


def validate(data, samples, equity_samples, seed):
    """Reject missing scenarios, illegal displayed actions or incomplete hand data."""
    if data["hands"] != hand_names():
        raise ValueError("unexpected ordering or missing hand classes")
    meta = data["meta"]
    if (meta["samples"], meta["equitySamples"], meta["seed"]) != (
        samples, equity_samples, str(seed)
    ):
        raise ValueError("run metadata differs from the requested simulation")

    profiles = {"pressure", "baseline"}
    if {profile["id"] for profile in meta["profiles"]} != profiles:
        raise ValueError("missing or unexpected opponent profiles")
    expected_spots = {
        (n, hero, None, None) for n in OPEN_SIZES for hero in range(n - 1)
    }
    expected_spots.update(
        (n, hero, opener, amount)
        for n, sizes in OPEN_SIZES.items()
        for hero in range(1, n)
        for opener in range(hero)
        for amount in sizes
    )
    expected = {(profile, *spot) for profile in profiles for spot in expected_spots}
    for spot in data["scenarios"]:
        n, hero, opener, amount = (spot[k] for k in ("players", "hero", "opener", "openTo"))
        key = (spot["profile"], n, hero, opener, amount)
        if key not in expected:
            raise ValueError(f"unexpected or duplicate scenario {key}")
        expected.remove(key)
        first_in = spot["mode"] == "rfi"
        if spot["mode"] != ("rfi" if opener is None else "vsOpen"):
            raise ValueError(f"incorrect mode {key}")
        live = 10 if hero == n - 1 else 5 if hero == n - 2 else 0
        pot = 15 + n * 5 + (0 if first_in else amount - (5 if opener == n - 2 else 0))
        if spot["pot"] != pot:
            raise ValueError(f"incorrect pot {key}")
        actions = spot["actions"]
        labels = [action["kind"] for action in actions]
        expected_non_raises = ["fold"] if first_in and hero != n - 2 else ["fold", "call"]
        if labels[:len(expected_non_raises)] != expected_non_raises or set(labels[len(expected_non_raises):]) != {"raise"}:
            raise ValueError(f"missing or unexpected actions {key}")
        raise_targets = []
        for action in actions:
            target, add = action["to"], action["add"]
            if not (live <= target <= 995 and target - live == add and target % 5 == 0):
                raise ValueError(f"incorrect chips in {key}: {action}")
            if action["kind"] == "raise":
                if not first_in and target < 2 * amount - 10:
                    raise ValueError(f"illegal raise in {key}: {action}")
                raise_targets.append(target)
            if action["kind"] == "call" and target != (10 if first_in else amount):
                raise ValueError(f"incorrect call in {key}: {action}")
        if sorted(set(raise_targets)) != raise_targets or (
            first_in and tuple(raise_targets) != OPEN_SIZES[n]
        ):
            raise ValueError(f"incorrect raise menu in {key}")
        rows = spot["rows"]
        if len(rows) != 169 or not 0 < spot["minEffectiveSamples"] <= samples + 0.001:
            raise ValueError(f"invalid sample or hand count in {key}")
        for best, ev, se in rows:
            if not (len(ev) == len(se) == len(actions) and 0 <= best < len(actions)):
                raise ValueError(f"invalid hand row in {key}")
            if not all(math.isfinite(value) for value in ev + se) or min(se) < 0:
                raise ValueError(f"non-finite estimates in {key}")
            if ev[0] != 0 or se[best] != 0 or ev[best] != max(ev):
                raise ValueError(f"incorrect action ranking in {key}")
    if expected:
        raise ValueError(f"{len(expected)} scenarios have no computed data")


def build(scratch, args):
    binary = scratch / "preflop-sim"
    result_file = scratch / "results.json"
    compiler = shlex.split(os.environ.get("CXX", "c++"))
    subprocess.run(
        [
            *compiler, "-std=c++17", "-O3", "-DNDEBUG", "-pthread",
            "-Wall", "-Wextra", "-Werror", str(DIRECTORY / "simulate.cpp"), "-o", str(binary),
        ],
        check=True,
    )
    subprocess.run(
        [str(binary), str(result_file), str(args.samples), str(args.equity_samples),
         str(args.seed), str(args.threads)],
        check=True,
    )
    results = json.loads(result_file.read_text(encoding="utf-8"))
    validate(results, args.samples, args.equity_samples, args.seed)
    return results


def render(results, output):
    template = (DIRECTORY / "page.html").read_text(encoding="utf-8")
    if template.count(MARKER) != 1:
        raise ValueError("template must have one strategy data marker")
    data = json.dumps(results, ensure_ascii=False, separators=(",", ":"), allow_nan=False)
    html = template.replace(MARKER, data.replace("<", "\\u003c"))
    with tempfile.NamedTemporaryFile(
        mode="w", encoding="utf-8", dir=output.parent, delete=False
    ) as file:
        staged = Path(file.name)
        try:
            file.write(html)
            file.close()
            os.chmod(staged, 0o644)
            os.replace(staged, output)
        finally:
            staged.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--samples", type=int, default=16384)
    parser.add_argument("--equity-samples", type=int, default=32768)
    parser.add_argument("--seed", type=int, default=5102026)
    parser.add_argument("--threads", type=int, default=min(12, os.cpu_count() or 1))
    parser.add_argument("--output", type=Path, default=OUTPUT)
    args = parser.parse_args()
    if not (128 <= args.samples <= 1_000_000 and 128 <= args.equity_samples <= 1_000_000):
        parser.error("sample counts must be between 128 and 1,000,000")
    if not (0 <= args.seed < 2**64 and 1 <= args.threads <= 64):
        parser.error("seed must be an unsigned 64-bit integer and threads must be between 1 and 64")
    output = args.output.resolve()
    if output.suffix != ".html" or output == DIRECTORY / "page.html":
        parser.error("output must be an HTML file other than the source template")

    with tempfile.TemporaryDirectory(prefix="texassolver-preflop-") as temp:
        results = build(Path(temp), args)
    render(results, output)
    print(f"Built {output} with {len(results['scenarios'])} verified scenarios")


if __name__ == "__main__":
    main()
