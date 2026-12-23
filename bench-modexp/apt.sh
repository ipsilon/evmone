#!/bin/bash
# Throwaway: runs the benchmark with the distribution compilers in an ubuntu:26.04 container.
set -euo pipefail
apt-get update -qq
DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends g++ g++-15 clang-22 python3 util-linux >/dev/null
rc=0
bench-modexp/ci.sh g++-15 "$@" || rc=1
bench-modexp/ci.sh clang++-22 "$@" || rc=1
exit $rc
