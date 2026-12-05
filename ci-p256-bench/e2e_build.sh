#!/bin/bash
# Usage: e2e_build.sh <out-dir> <kernel>...   — builds evmone-precompiles-bench (static) per
# kernel: v2 = the committed inline-asm kernel, absN = the asm blocks (EXP_P256_ABS=N), absNaM =
# them aligned to M bytes, otherwise ci-p256-bench/e2e_k/<kernel>.S via EXP_P256_ASM. The prefix
# np- builds no-PIC code (evmone's default toolchain builds PIC code also for static libraries).
# Prints the address of the kernel in each binary.
set -e
d=$(cd "$(dirname "$0")" && pwd)
o=$(mkdir -p "$1" && cd "$1" && pwd)
shift
for k in "$@"; do
    b=$o/build; n=$k; cfg=()
    if [[ $k == np-* ]]; then
        b=$o/build-np; n=${k#np-}
        cfg=(-DTOOLCHAIN=cxx17 "-DCMAKE_C_FLAGS=-fno-pic -fno-pie" "-DCMAKE_CXX_FLAGS=-fno-pic -fno-pie")
    fi
    if [ ! -f "$b/CMakeCache.txt" ]; then
        cmake -S "$d/.." -B "$b" -G Ninja -DCMAKE_BUILD_TYPE=Release -DEVMONE_TESTING=ON \
            -DBUILD_SHARED_LIBS=OFF -DCMAKE_EXE_LINKER_FLAGS=-static "${cfg[@]}" > /dev/null
    fi
    case $n in
    v2) a=(-DEXP_P256_ASM= -DEXP_P256_ABS= -DEXP_P256_ALIGN=) ;;
    abs?a*) a=(-DEXP_P256_ASM= -DEXP_P256_ABS="${n:3:1}" -DEXP_P256_ALIGN="${n:5}") ;;
    abs?) a=(-DEXP_P256_ASM= -DEXP_P256_ABS="${n:3:1}" -DEXP_P256_ALIGN=) ;;
    *) a=(-DEXP_P256_ASM="$d/e2e_k/$n.S" -DEXP_P256_ABS= -DEXP_P256_ALIGN=) ;;
    esac
    cmake -S "$d/.." -B "$b" "${a[@]}" > /dev/null
    cmake --build "$b" --target evmone-precompiles-bench > /dev/null
    cp "$b/bin/evmone-precompiles-bench" "$o/pv_$k"
    printf 'ADDR\t%s\t%s\n' "$k" "$(nm "$o/pv_$k" | grep -E 'mul_mont_256_p256_adx|p256_mul_mont$' | tr '\n' ' ')"
done
c++ -O2 -static -o "$o/cpu" "$d/cpu.cpp"
