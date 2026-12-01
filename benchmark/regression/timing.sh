#!/usr/bin/env bash
# Interleaved wall-time and peak-RSS comparison of two texassolver-console builds.
#
# Usage: timing.sh <binary_a> <binary_b> <outdir> [runs] [threads] [config]
#   runs       runs per binary, alternating A,B,A,B,... (default 3)
#   threads    overrides set_thread_num in the config (default 8)
#   config     solver config (default timing.txt next to this script)
#   RESOURCES  optional env var: directory containing compairer/ (default <repo>/resources)
#
# Run directories are kept as <outdir>/a<i>/ and <outdir>/b<i>/. The summary (also saved
# to <outdir>/summary.txt) lists wall time and peak RSS per run plus median/min/max per
# binary; finally the outputs of every B run are compared with the first successful A run
# via compare.py.
# A run killed by a signal is retried up to MAX_ATTEMPTS times in total (default 10; the
# unmodified solver aborts often, see run.sh). Failed runs are excluded from the statistics.
set -u

if [ $# -lt 3 ]; then
    awk 'NR > 1 && /^#/ { sub(/^# ?/, ""); print; next } NR > 1 { exit }' "$0"
    exit 2
fi

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
abs() { echo "$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"; }
bin_a=$(abs "$1")
bin_b=$(abs "$2")
mkdir -p "$3"
out=$(cd "$3" && pwd)
runs=${4:-3}
threads=${5:-8}
config=$(abs "${6:-$here/timing.txt}")
resources=${RESOURCES:-$repo/resources}
max_attempts=${MAX_ATTEMPTS:-10}

for i in $(seq 1 "$runs"); do
    for label in a b; do
        if [ $label = a ]; then bin=$bin_a; else bin=$bin_b; fi
        dir="$out/$label$i"
        rm -rf "$dir"
        mkdir -p "$dir"
        sed "s/^set_thread_num .*/set_thread_num $threads/" "$config" > "$dir/config.txt"
        # Retry runs killed by a signal (data race of the original RiverRangeManager, see run.sh).
        attempt=0
        while :; do
            attempt=$((attempt + 1))
            (cd "$dir" && /usr/bin/time -l -o time.txt "$bin" -i config.txt -r "$resources" > log.txt 2>&1)
            rc=$?
            if [ $rc -le 128 ] || [ $attempt -ge "$max_attempts" ]; then
                break
            fi
            mv "$dir/log.txt" "$dir/log.attempt$attempt.txt"
        done
        echo "$rc" > "$dir/exit_code.txt"
        echo "$label$i exit=$rc attempts=$attempt $(awk '/ real /{print $1 " s"; exit}' "$dir/time.txt")"
    done
done

python3 - "$out" "$runs" "$bin_a" "$bin_b" <<'EOF' | tee "$out/summary.txt"
import statistics, sys
from pathlib import Path

out, runs = Path(sys.argv[1]), int(sys.argv[2])
print(f"A = {sys.argv[3]}\nB = {sys.argv[4]}")
print(f"{'run':6s} {'wall_s':>8s} {'max_rss_mb':>11s}")
stats = {"a": ([], []), "b": ([], [])}
for i in range(1, runs + 1):
    for label in "ab":
        run_dir = out / f"{label}{i}"
        if (run_dir / "exit_code.txt").read_text().strip() != "0":
            print(f"{label}{i}: failed (excluded)")
            continue
        text = (run_dir / "time.txt").read_text()
        wall = rss = None
        for line in text.splitlines():
            parts = line.split()
            if len(parts) > 1 and parts[1] == "real":
                wall = float(parts[0])
            if line.strip().endswith("maximum resident set size"):
                rss = int(parts[0]) / 1048576
        if wall is None or rss is None:
            print(f"{label}{i}: no timing data")
            continue
        stats[label][0].append(wall)
        stats[label][1].append(rss)
        print(f"{label}{i:<5d} {wall:8.2f} {rss:11.1f}")
for label in "ab":
    walls, rsss = stats[label]
    if walls:
        print(f"{label.upper()}: wall median {statistics.median(walls):.2f} s (min {min(walls):.2f}, max {max(walls):.2f}); "
              f"peak RSS median {statistics.median(rsss):.1f} MB (min {min(rsss):.1f}, max {max(rsss):.1f})")
if stats["a"][0] and stats["b"][0]:
    print(f"speedup (median A / median B): {statistics.median(stats['a'][0]) / statistics.median(stats['b'][0]):.3f}x")
EOF

status=0
reference=
for i in $(seq 1 "$runs"); do
    if [ "$(cat "$out/a$i/exit_code.txt")" = 0 ]; then reference="$out/a$i"; break; fi
done
if [ -z "$reference" ]; then
    echo "no successful run of binary A to compare with"
    exit 1
fi
for i in $(seq 1 "$runs"); do
    python3 "$here/compare.py" "$reference" "$out/b$i" || status=1
done
exit $status
