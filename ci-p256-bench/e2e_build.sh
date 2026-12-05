#!/bin/sh
# Usage: e2e_build.sh <out-dir> <kernel>...   — builds evmone-precompiles-bench (static) once per
# kernel: "v2" = the inline-asm kernel, otherwise ci-p256-bench/k/<kernel>.S via EXP_P256_ASM.
set -e
d=$(cd "$(dirname "$0")" && pwd)
o=$(mkdir -p "$1" && cd "$1" && pwd)
shift
cmake -S "$d/.." -B "$o/build" -DCMAKE_BUILD_TYPE=Release -DEVMONE_TESTING=ON \
    -DBUILD_SHARED_LIBS=OFF -DCMAKE_EXE_LINKER_FLAGS=-static > /dev/null
for k in "$@"; do
    if [ "$k" = v2 ]; then a=; else a="$d/e2e_k/$k.S"; fi
    cmake -S "$d/.." -B "$o/build" -DEXP_P256_ASM="$a" > /dev/null
    cmake --build "$o/build" --target evmone-precompiles-bench -j"$(nproc)" > /dev/null
    cp "$o/build/bin/evmone-precompiles-bench" "$o/pv_$k"
done
c++ -O2 -static -o "$o/cpu" "$d/cpu.cpp"
