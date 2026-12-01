#!/usr/bin/env python3
"""Compare two output directories written by run.sh (or timing.sh run directories).

For every config directory present in either side:
  * every *.json dump must be byte-identical,
  * the exploitability lines of log.txt ("Iter: ...", "... exploitability ...") must match,
    except the end-of-solve summary line, which also carries timing and memory figures,
  * tmp_log.txt (solver JSON log) must match on its "iteration" and "exploitibility" fields.
Timing lines and fields are ignored. Exit status 0 means everything is identical.

Usage: compare.py <dir_a> <dir_b>
"""
import hashlib
import json
import re
import sys
from pathlib import Path

EXPLOITABILITY = re.compile(r"Iter: |exploitability")
SUMMARY = re.compile(r"^(Summary:|汇总:)")


def run_dirs(root):
    if (root / "log.txt").exists():
        return {".": root}
    return {p.name: p for p in sorted(root.iterdir()) if p.is_dir()}


def exploitability_lines(path):
    if not path.exists():
        return None
    lines = (line.strip() for line in path.read_text(errors="replace").splitlines())
    return [line for line in lines if EXPLOITABILITY.search(line) and not SUMMARY.match(line)]


def solver_log(path):
    if not path.exists():
        return None
    rows = []
    for line in path.read_text().splitlines():
        if line.strip():
            obj = json.loads(line)
            rows.append({k: obj.get(k) for k in ("iteration", "exploitibility")})
    return rows


def first_difference(a, b):
    n = min(len(a), len(b))
    for i in range(n):
        if a[i] != b[i]:
            return i
    return n


def compare_run(dir_a, dir_b):
    problems = []
    dumps = sorted({p.name for p in dir_a.glob("*.json")} | {p.name for p in dir_b.glob("*.json")})
    if not dumps:
        problems.append("no JSON dumps")
    for name in dumps:
        fa, fb = dir_a / name, dir_b / name
        if not fa.exists() or not fb.exists():
            problems.append(f"{name}: missing on {'A' if not fa.exists() else 'B'}")
            continue
        da, db = fa.read_bytes(), fb.read_bytes()
        if da != db:
            pos = first_difference(da, db)
            problems.append(f"{name}: differs at byte {pos} (A {len(da)} bytes, B {len(db)} bytes): "
                            f"A ...{da[max(0, pos - 40):pos + 40]!r} B ...{db[max(0, pos - 40):pos + 40]!r}")
    la, lb = exploitability_lines(dir_a / "log.txt"), exploitability_lines(dir_b / "log.txt")
    if la is None or lb is None:
        problems.append("log.txt missing")
    elif not la:
        problems.append("no exploitability lines in log.txt")
    elif la != lb:
        i = first_difference(la, lb)
        problems.append(f"log.txt exploitability line {i} differs: "
                        f"A {la[i] if i < len(la) else '<end>'!r} B {lb[i] if i < len(lb) else '<end>'!r}")
    ta, tb = solver_log(dir_a / "tmp_log.txt"), solver_log(dir_b / "tmp_log.txt")
    if ta != tb:
        problems.append(f"tmp_log.txt differs: A {ta} B {tb}")
    return problems, dumps


def main():
    if len(sys.argv) != 3:
        print(__doc__.strip())
        return 2
    root_a, root_b = Path(sys.argv[1]), Path(sys.argv[2])
    runs_a, runs_b = run_dirs(root_a), run_dirs(root_b)
    failed = False
    for name in sorted(set(runs_a) | set(runs_b)):
        if name not in runs_a or name not in runs_b:
            print(f"{name:16s} MISSING on {'A' if name not in runs_a else 'B'}")
            failed = True
            continue
        problems, dumps = compare_run(runs_a[name], runs_b[name])
        if problems:
            failed = True
            print(f"{name:16s} DIFFERENT")
            for p in problems:
                print(f"    {p}")
        else:
            digest = hashlib.sha256(b"".join((runs_a[name] / d).read_bytes() for d in dumps)).hexdigest()[:16]
            print(f"{name:16s} identical ({', '.join(dumps)}; sha256 {digest})")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
