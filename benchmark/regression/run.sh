#!/usr/bin/env bash
# Runs every regression config with one texassolver-console binary and keeps the
# logs and dumps, so that two builds can be compared with compare.py.
#
# Usage: run.sh <texassolver-console> <outdir> [threads] [resource_dir]
#   threads       overrides set_thread_num in every config (default 8)
#   resource_dir  directory that contains compairer/ (default <repo>/resources)
#   CONFIGS       optional env var: space-separated config names to run (default: all)
#
# Each config runs in <outdir>/<name>/ with config.txt, log.txt (stdout+stderr),
# time.txt (/usr/bin/time -l), tmp_log.txt (solver JSON log) and the JSON dumps.
# Configs named shortdeck_* run with -m shortdeck. A run killed by a signal is
# retried up to MAX_ATTEMPTS times in total (default 10): the RiverRangeManager cache of
# the original code has a data race that often aborts a run (attempts are listed in
# summary.txt).
set -u

if [ $# -lt 2 ]; then
    awk 'NR > 1 && /^#/ { sub(/^# ?/, ""); print; next } NR > 1 { exit }' "$0"
    exit 2
fi

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
bin=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
mkdir -p "$2"
out=$(cd "$2" && pwd)
threads=${3:-8}
resources=${4:-$repo/resources}
max_attempts=${MAX_ATTEMPTS:-10}

if [ ! -x "$bin" ]; then
    echo "binary not found or not executable: $bin" >&2
    exit 2
fi

names=${CONFIGS:-$(cd "$here/configs" && ls *.txt | sed 's/\.txt$//')}
summary="$out/summary.txt"
printf '%-16s %5s %8s %10s %12s\n' config exit attempts wall_s max_rss_mb > "$summary"
status=0

for name in $names; do
    cfg="$here/configs/$name.txt"
    dir="$out/$name"
    rm -rf "$dir"
    mkdir -p "$dir"
    sed "s/^set_thread_num .*/set_thread_num $threads/" "$cfg" > "$dir/config.txt"
    mode=holdem
    case "$name" in shortdeck_*) mode=shortdeck ;; esac

    attempt=0
    while :; do
        attempt=$((attempt + 1))
        rm -f "$dir"/*.json "$dir/tmp_log.txt"
        (cd "$dir" && /usr/bin/time -l -o time.txt "$bin" -i config.txt -r "$resources" -m "$mode" > log.txt 2>&1)
        rc=$?
        if [ $rc -le 128 ] || [ $attempt -ge "$max_attempts" ]; then
            break
        fi
        mv "$dir/log.txt" "$dir/log.attempt$attempt.txt"
    done

    wall=$(awk '/ real /{print $1; exit}' "$dir/time.txt")
    rss=$(awk '/maximum resident set size/{printf "%.1f", $1 / 1048576; exit}' "$dir/time.txt")
    printf '%-16s %5s %8s %10s %12s\n' "$name" "$rc" "$attempt" "${wall:-?}" "${rss:-?}" >> "$summary"
    [ $rc -eq 0 ] || status=1
done

cat "$summary"
exit $status
