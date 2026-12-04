#!/bin/sh
# Usage: build.sh <out-dir> [c++ compiler]
# Builds one test binary per kernel and a single benchmark binary with all kernels.
set -e
d=$(cd "$(dirname "$0")" && pwd)
o=$1
cxx=${2:-c++}
mkdir -p "$o"
: > "$o/kernels.inc"
for f in "$d"/k/*.S; do
    n=$(basename "$f" .S)
    $cxx -c -o "$o/k_$n.o" "$f"
    objcopy --redefine-sym p256_mul_mont=k_$n "$o/k_$n.o"
    echo "K($n)" >> "$o/kernels.inc"
    [ "$n" = null ] || $cxx -O2 -std=c++20 -static -o "$o/test_$n" "$d/test.cpp" "$d/abi_check.S" "$f"
done
$cxx -O2 -std=c++20 -static -I"$o" -o "$o/bench" "$d/bench.cpp" "$o"/k_*.o
