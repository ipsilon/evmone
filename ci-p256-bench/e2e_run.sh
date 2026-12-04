#!/bin/sh
# Usage: e2e_run.sh [reps] <dir>...   — p256verify time (ns) per kernel binary pv_<kernel> in each
# dir, all binaries alternated; prints E2E <dir>:<kernel> <ns>.
reps=$1
shift
"$1/cpu"
for r in $(seq "$reps"); do
    for d in "$@"; do
        for b in "$d"/pv_*; do
            t=$("$b" --benchmark_filter=p256verify --benchmark_min_time=0.2s 2>/dev/null |
                awk '/p256verify/ {print $3}')
            printf 'E2E\t%s:%s\t%s\n' "${d##*/}" "${b##*/pv_}" "$t"
        done
    done
done
