# P-256 Montgomery multiplication kernels: CI benchmark (throwaway)

Kernels (`k/`, from ~/proj/p256-mont), same ABI as evmone's mul_mont function pointer:

- `ref` — single-block CIOS reference (kernel_ref.S)
- `evmone` — the inline-asm kernel committed on exp/p256-adx, compiled by clang 23
- `sched` — CIOS, ADCX reductions, x in registers (sched/kernel_sched.S)
- `p1mem` — sched with p words from memory (regs/k_p1mem.S)
- `sos` — SOS + P-256 S-reduction, 20 MULX (kernel_sos.S)
- `rpso` — CIOS with mixed reduction rows R,P,S,O, 19 MULX (kernel_rpso.S)
- `rrrr`, `ssss`, `xxxx` — CIOS with uniform reduction rows (reduction/k2_*.S)
- `ossl` — OpenSSL-style reduction (reduction/k_ossl.S)
- `null` — copies x: the call overhead floor

`build.sh <dir> [cxx]` builds per-kernel tests and one benchmark binary; `run.sh <dir> [rounds]`
runs them. Cycles from perf when available, otherwise TSC calibrated by a dependent add chain.
