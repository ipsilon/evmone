#!/bin/bash
# Throwaway: times the modexp variants in bench-modexp/v. main2 is main with another code offset (the noise level).
# usage: run.sh <name> <c++ compiler> [flags...]
set -euo pipefail
cd "$(dirname "$0")"
name=$1; cxx=$2; shift 2
echo "### $name: $($cxx --version | head -1)"
if [ "$(uname -s)" = Darwin ]; then sysctl -n machdep.cpu.brand_string; sw_vers -productVersion; fi
o=${OUT:-out}/$name; mkdir -p "$o"
c++ -O2 -std=c++20 -o "$o/runner" runner.cpp ${LDL:-}
FL=(-w -std=c++23 -O3 -DNDEBUG -fPIC -fvisibility=hidden -fvisibility-inlines-hidden -fno-stack-protector -I../include -Iinc "$@")
libs=()
for v in main main2 k1 k2 k4 k5; do
  src=v/$v; pads=(0 8); [ $v = main2 ] && src=v/main && pads=(4 12)
  for p in "${pads[@]}"; do
    # Shift the code by p nops.
    { echo '__asm__(".text\n.rept '$p'\nnop\n.endr");'; echo "#include \"$PWD/$src/modexp.cpp\""; } > "$o/$v.$p.cpp"
    $cxx "${FL[@]}" -I$src -I../lib/evmone_precompiles -c "$o/$v.$p.cpp" -o "$o/$v.$p.o" &
  done
  wait
  $cxx "${FL[@]}" -I../lib/evmone_precompiles -c shim.cpp -o "$o/shim.o"
  for p in "${pads[@]}"; do $cxx -w -shared -o "$o/$v.$p.so" "$o/$v.$p.o" "$o/shim.o"; libs+=("$o/$v.$p.so"); done
  size "$o/$v.${pads[0]}.o" | tail -1
done
python3 -I report.py "$o/runner" "${ROUNDS:-25}" "${PROCS:-3}" "${libs[@]}"
