#!/bin/bash
# Throwaway: prints the CPU and runs the benchmark pinned to one CPU. usage: ci.sh <c++ compiler> [flags...]
set -euo pipefail
cd "$(dirname "$0")/.."
export VARIANTS="main main2 pr kern" REPORT=report.py N="${N:-15 3}"
pin=()
if [ "$(uname -s)" = Linux ]; then
  export LDL=-ldl
  echo "CPU: $(LC_ALL=C lscpu | grep -E '^(Model name|Vendor ID|CPU\(s\)|Thread)' | tr -s ' ' | tr '\n' ';')"
  grep -m1 -E 'uarch|CPU part' /proc/cpuinfo || true
  cpu=$(python3 -I -c 'import os; print(max(os.sched_getaffinity(0)))'); pin=(taskset -c "$cpu")
fi
c=$1; shift
${pin[@]+"${pin[@]}"} bench-modexp/run.sh "$(basename "$c")" "$c" "$@"
