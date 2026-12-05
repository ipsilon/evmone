// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "modarith.hpp"

#ifdef __x86_64__
#include <cpuid.h>

namespace evmone::crypto
{
extern const bool cpu_has_adx = []() noexcept {
    unsigned eax = 0;
    unsigned ebx = 0;
    unsigned ecx = 0;
    unsigned edx = 0;
    return __get_cpuid_count(7, 0, &eax, &ebx, &ecx, &edx) != 0 && (ebx & bit_BMI2) != 0 &&
           (ebx & bit_ADX) != 0;
}();

EVMONE_NOCF_CHECK intx::uint256 mul_mont_256_generic(
    const intx::uint256& x, const intx::uint256& y, const intx::uint256& m, uint64_t m_inv) noexcept
{
    return mul_mont_generic(x, y, m, m_inv);
}

#ifdef EXP_P256_ASM
#ifdef __clang__
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
#endif
extern "C" EVMONE_NOCF_CHECK intx::uint256 p256_mul_mont(const intx::uint256& x,
    const intx::uint256& y, const intx::uint256& m, uint64_t m_inv) noexcept;
#endif

namespace
{
// EXP_P256_ABS: 0 = the committed row helpers, 1 and 2 = the building blocks of C-gx-RRRr-m
// and S-xe-aa.
// Aligned as the reference kernels, or to EXP_P256_ALIGN bytes.
#ifndef EXP_P256_ALIGN
#define EXP_P256_ALIGN 32
#endif
EVMONE_NOCF_CHECK [[maybe_unused, gnu::noinline, gnu::aligned(EXP_P256_ALIGN)]] intx::uint256
mul_mont_256_p256_adx(
    const intx::uint256& x, const intx::uint256& y, const intx::uint256&, uint64_t) noexcept
{
#if EXP_P256_ABS == 1
    return p256_blocks::mul_cios(x, y);
#elif EXP_P256_ABS == 2
    return p256_blocks::mul_sos(x, y);
#else
    return p256_adx::mul(x, y);
#endif
}
}  // namespace

constinit decltype(&mul_mont_256_generic) mul_mont_256_p256_ptr = mul_mont_256_generic;

namespace
{
[[maybe_unused]] const bool adx_selected = []() noexcept {
    if (cpu_has_adx)
#ifdef EXP_P256_ASM
        mul_mont_256_p256_ptr = p256_mul_mont;
#else
        mul_mont_256_p256_ptr = mul_mont_256_p256_adx;
#endif
    return cpu_has_adx;
}();
}  // namespace
}  // namespace evmone::crypto
#endif
