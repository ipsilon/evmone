#!/bin/sh
# Usage: run.sh <build-dir> [rounds]   — tests every kernel, then benchmarks all of them.
set -e
o=$1
for t in "$o"/test_*; do printf '%s: ' "${t##*/test_}"; "$t" ${TESTN:-100000}; done
"$o/bench" ${2:-40}
