// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2023 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <intx/intx.hpp>
#include <cassert>

namespace evmone::crypto
{
/// Computes the modular inverse of a modulo 2³², satisfying a⋅inv = 1 mod 2³².
/// Only odd arguments are invertible modulo a power of two.
constexpr uint32_t modinv_pow2(uint32_t a) noexcept
{
    assert(a % 2 == 1);  // The argument must be odd, otherwise the inverse does not exist.

    // Start with inversion mod 2⁴, which is a³ mod 2⁴ (for odd a).
    // All 8 cases can be verified manually, but the formal explanation can be found in:
    // https://en.wikipedia.org/wiki/Multiplicative_group_of_integers_modulo_n#Powers_of_2.
    // This is better tradeoff than a mod 2² plus one Newton-Raphson iteration.
    // We also avoid explicit mod 2⁴ because the top garbage bits are fine.
    auto inv = a * a * a;

    // Use the Newton–Raphson numeric method, see e.g.
    // https://gmplib.org/~tege/divcnst-pldi94.pdf#page=9, formula (9.2)
    // Each iteration doubles the number of correct bits, starting from 4:
    // 8, 16, 32, ..., so for 32-bit value we need 3 iterations.
    constexpr auto ITERATIONS = std::countr_zero(sizeof(a) * 8 / 4);
    for (auto i = 0; i < ITERATIONS; ++i)
        inv *= 2 - a * inv;  // Overflows are fine because they wrap around modulo 2³².

    assert(inv * a == 1);  // Verify the result.
    return inv;
}

/// Computes the modular inverse of a modulo 2⁶⁴, satisfying a⋅inv = 1 mod 2⁶⁴.
/// Only odd arguments are invertible modulo a power of two.
constexpr uint64_t modinv_pow2(uint64_t a) noexcept
{
    assert(a % 2 == 1);  // The argument must be odd, otherwise the inverse does not exist.
    uint64_t inv = modinv_pow2(static_cast<uint32_t>(a));  // Start with inversion mod 2³².
    inv *= 2 - a * inv;    // One Newton-Raphson iteration: 64 bits correct.
    assert(inv * a == 1);  // Verify the result.
    return inv;
}

/// Compute the modulus inverse for Montgomery multiplication, i.e., N': mod⋅N' = 2⁶⁴-1.
template <typename UintT>
constexpr uint64_t compute_mont_mod_inv(const UintT& mod) noexcept
{
    // Compute the inversion mod[0]⁻¹ mod 2⁶⁴, then the final result is N' = -mod[0]⁻¹
    // because this gives mod⋅N' = -1 mod 2⁶⁴ = 2⁶⁴-1.
    return -modinv_pow2(mod[0]);
}

/// Computes a⋅b + t + c, which always fits in 128 bits. Returns {high word, low word}.
constexpr std::pair<uint64_t, uint64_t> addmul(
    uint64_t t, uint64_t a, uint64_t b, uint64_t c) noexcept
{
    const auto p = intx::mac(t, a, b, c);
    return {p[1], p[0]};
}

/// Multiplies multi-word x by single word y: r[] = x[] * y. Returns the carry word.
constexpr uint64_t mul(std::span<uint64_t> r, std::span<const uint64_t> x, uint64_t y) noexcept
{
    assert(r.size() == x.size());

    uint64_t c = 0;
#pragma GCC unroll 4
    for (size_t i = 0; i != x.size(); ++i)
        std::tie(c, r[i]) = addmul(0, x[i], y, c);
    return c;
}

/// Multiplies each word of x by y and adds the matching word of p, propagating a carry to the next
/// word. Starts with the initial carry c. Stores the result in r. Returns the final carry.
/// r[] = p[] + x[] * y (+ c).
constexpr uint64_t addmul(std::span<uint64_t> r, std::span<const uint64_t> p,
    std::span<const uint64_t> x, uint64_t y, uint64_t c = 0) noexcept
{
    assert(r.size() == p.size());
    assert(r.size() == x.size());

#pragma GCC unroll 4
    for (size_t i = 0; i != x.size(); ++i)
        std::tie(c, r[i]) = addmul(p[i], x[i], y, c);
    return c;
}

/// Computes the step i of the Montgomery multiplication with the Coarsely Integrated Operand
/// Scanning (CIOS) method, 2.3.2 of "High-Speed Algorithms & Architectures For Number-Theoretic
/// Cryptosystems", https://www.microsoft.com/en-us/research/wp-content/uploads/1998/06/97Acar.pdf:
/// adds x[]⋅y_i to t[], or for the first step sets t[] to it, then adds the multiple of mod[] that
/// cancels the low word, and shifts t[] down by a word, the carry in and out being its top bit.
/// t must not alias x.
[[gnu::always_inline]] constexpr bool cios_step(std::span<uint64_t> t, std::span<const uint64_t> x,
    uint64_t y_i, bool first, std::span<const uint64_t> mod, uint64_t mod_inv, bool carry) noexcept
{
    const auto n = t.size();
    const auto c1 = first ? mul(t, x, y_i) : addmul(t, t, x, y_i);

    const auto m = t[0] * mod_inv;
    // The low word of mod[0]⋅m + t[0] is 0, so it carries out exactly when t[0] != 0.
    assert(mod[0] * m + t[0] == 0);
    const auto p_hi = intx::umul(mod[0], m)[1] + uint64_t{t[0] != 0};

    const auto c3 = addmul(t.first(n - 1), t.subspan(1), mod.subspan(1), m, p_hi);
    std::tie(t[n - 1], carry) = intx::addc(c1, c3, carry);
    return carry;
}

// The x86-64 Montgomery multiplication kernels use all registers: let the callers save only the
// registers they need.
#ifdef __x86_64__
#if __has_attribute(preserve_none)
#define EVMONE_PRESERVE_NONE __attribute__((preserve_none))
#endif
#endif
#ifndef EVMONE_PRESERVE_NONE
#define EVMONE_PRESERVE_NONE
#endif

#ifdef __x86_64__
#if defined(__BMI2__) && defined(__ADX__)
inline constexpr bool cpu_has_adx = true;
#else
/// Whether the CPU has the BMI2 and ADX instructions, set at the program start (false until then).
[[gnu::visibility("hidden")]] extern const bool cpu_has_adx;
#endif

/// Computes the Montgomery product x⋅y⋅2⁻²⁵⁶ mod m with portable code, a value below 2²⁵⁶.
/// Requires odd m and m⋅m_inv ≡ -1 (mod 2⁶⁴). The result is less than m if x < m.
EVMONE_PRESERVE_NONE intx::uint256 mul_mont_256_generic(const intx::uint256& x,
    const intx::uint256& y, const intx::uint256& m, uint64_t m_inv) noexcept;

// The kernels below compute mul_mont_256_generic() with the BMI2 and ADX instructions if the CPU
// has them: the program start sets them, they run mul_mont_256_generic() until then.

/// The Montgomery multiplication kernel for any m.
[[gnu::visibility("hidden")]] extern decltype(&mul_mont_256_generic) mul_mont_256;

/// The Montgomery multiplication kernel for m < 2²⁵⁵. Requires x ≤ 2²⁵⁶ − m.
[[gnu::visibility("hidden")]] extern decltype(&mul_mont_256_generic) mul_mont_256_sparse;
#endif

/// Subtracts mod from the value s + carry⋅2^(64N) of the N words of s if it is at least mod, word
/// by word, I being the word indices. Requires the value below mod + 2^(64N). The result is below
/// 2^(64N), and below mod if the value is below 2⋅mod.
template <typename UintT, typename Words, size_t... I>
[[gnu::always_inline]] constexpr UintT final_sub(
    const Words& s, bool carry, const UintT& mod, std::index_sequence<I...>) noexcept
{
    // The words are separate variables, not loops over arrays, so that GCC keeps them in registers
    // instead of copying the values through memory.
    uint64_t d[sizeof...(I)];
    bool borrow = false;
    ((std::tie(d[I], borrow) = intx::subc(s[I], mod[I], borrow)), ...);
    // Select with a mask: GCC compiles a conditional select to branches, which mispredict.
    const auto mask = uint64_t{0} - (!carry && borrow);
    return UintT{(d[I] ^ ((s[I] ^ d[I]) & mask))...};
}

/// Subtracts mod from the value t + carry⋅R for R = 2^(64⋅N) of N-word UintT, as final_sub() above.
template <typename UintT>
[[gnu::always_inline]] constexpr UintT final_sub(
    const UintT& t, bool carry, const UintT& mod) noexcept
{
    return final_sub(t, carry, mod, std::make_index_sequence<UintT::num_words>{});
}

/// Computes the Montgomery product x⋅y⋅R⁻¹ mod mod for R = 2^(64⋅N) of N-word UintT, portably.
/// Requires odd mod and mod⋅mod_inv ≡ -1 (mod 2⁶⁴). The result is below R, and less than mod if
/// x < mod.
template <typename UintT>
constexpr UintT mul_mont_generic(
    const UintT& x, const UintT& y, const UintT& mod, uint64_t mod_inv) noexcept
{
    constexpr auto S = UintT::num_words;
    const std::span<const uint64_t, S> xs{&x[0], S};
    const std::span<const uint64_t, S> ms{&mod[0], S};

    UintT t;
    const std::span<uint64_t, S> ts{&t[0], S};
    auto carry = cios_step(ts, xs, y[0], true, ms, mod_inv, false);
    for (size_t i = 1; i != S; ++i)
        carry = cios_step(ts, xs, y[i], false, ms, mod_inv, carry);

    // TODO: The carry is 0 for sparse modulus.
    return final_sub(t, carry, mod);
}

/// Computes (9x + y) % mod. Requires x < mod, y ≤ mod and mod ≥ 2⁶⁴.
/// If Lazy, computes a value below 2⋅mod congruent to it, and requires x < 2⋅mod and y ≤ 2⋅mod
/// instead, with 2⋅mod representable.
/// The result keeps the form of the arguments: 9⋅aR + bR = (9a + b)R,
/// so this also works for arguments in Montgomery form.
template <bool Lazy = false, typename UintT>
[[gnu::always_inline]] constexpr UintT modmuladd9(
    const UintT& x, const UintT& y, const UintT& mod) noexcept
{
    constexpr unsigned K = Lazy ? 2 : 1;
    assert(x < K * mod);
    assert(y <= K * mod);

    constexpr auto S = UintT::num_words;  // TODO(C++23): Make it static
    using WideT = intx::uint<UintT::num_bits + 64>;

    WideT t;
    uint64_t c = 0;
    for (size_t i = 0; i != S; ++i)
        std::tie(c, t[i]) = addmul(y[i], x[i], 9, c);
    t[S] = c;

    // Estimate the quotient t / mod from the top bits: the shift s makes t >> s fit in a word
    // because t < 10K⋅mod < 2^(3+K)⋅mod. The estimate is the exact quotient or one less,
    // so a single conditional subtraction completes the reduction, which Lazy skips.
    const auto s = UintT::num_bits - intx::clz(mod) - 64 + 3 + K;
    const auto d = static_cast<uint64_t>(mod >> s) + 1;
    const auto q = static_cast<uint64_t>(t >> s) / d;

    c = 0;
    WideT qm;
    for (size_t i = 0; i != S; ++i)
        std::tie(c, qm[i]) = addmul(0, mod[i], q, c);
    qm[S] = c;

    t -= qm;
    if constexpr (Lazy)
        return static_cast<UintT>(t);
    const auto [r, borrow] = intx::subc(t, WideT{mod});
    return static_cast<UintT>(borrow ? t : r);
}

/// Performs a modular addition word by word, I being the word indices.
/// Requires x < mod and y < mod.
template <typename UintT, size_t... I>
[[gnu::always_inline]] constexpr UintT modadd(
    const UintT& x, const UintT& y, const UintT& mod, std::index_sequence<I...> words) noexcept
{
    // Word by word, as final_sub().
    uint64_t s[sizeof...(I)];
    bool carry = false;  // TODO: cannot overflow if modulus is sparse (e.g. 255 bits).
    ((std::tie(s[I], carry) = intx::addc(x[I], y[I], carry)), ...);
    return final_sub(s, carry, mod, words);
}

/// Performs a modular addition. Requires x < mod and y < mod.
template <typename UintT>
[[gnu::always_inline]] constexpr UintT modadd(
    const UintT& x, const UintT& y, const UintT& mod) noexcept
{
    assert(x < mod);
    assert(y < mod);
    return modadd(x, y, mod, std::make_index_sequence<UintT::num_words>{});
}

/// Performs a modular subtraction word by word, I being the word indices.
/// Requires x < mod and y < mod.
template <typename UintT, size_t... I>
[[gnu::always_inline]] constexpr UintT modsub(
    const UintT& x, const UintT& y, const UintT& mod, std::index_sequence<I...>) noexcept
{
    // Written word by word for GCC, as modadd().
    uint64_t d[sizeof...(I)];
    bool borrow = false;
    ((std::tie(d[I], borrow) = intx::subc(x[I], y[I], borrow)), ...);
    auto mask = uint64_t{0} - borrow;
#if defined(__clang__)
    // With a constant modulus, Clang makes the masked words a select, which the x86 backend
    // turns into a mispredicting branch in loops.
    if (!std::is_constant_evaluated())
        asm("" : "+r"(mask));
#endif
    bool carry = false;
    ((std::tie(d[I], carry) = intx::addc(d[I], mod[I] & mask, carry)), ...);
    return UintT{d[I]...};
}

/// Computes r = x + y mod 2^(64N) for the N-word arrays, I being the word indices.
template <size_t N, size_t... I>
[[gnu::always_inline]] constexpr void add(std::array<uint64_t, N>& r,
    const std::array<uint64_t, N>& x, const std::array<uint64_t, N>& y,
    std::index_sequence<I...>) noexcept
{
    // Word by word, not a loop: GCC scalarizes the arrays before it unrolls loops over them.
    bool carry = false;
    ((std::tie(r[I], carry) = intx::addc(x[I], y[I], carry)), ...);
}

/// Computes r = x − y mod 2^(64N) for the N-word arrays, I being the word indices. Returns the
/// borrow.
template <size_t N, size_t... I>
[[gnu::always_inline]] constexpr bool sub(std::array<uint64_t, N>& r,
    const std::array<uint64_t, N>& x, const std::array<uint64_t, N>& y,
    std::index_sequence<I...>) noexcept
{
    // Word by word, as add().
    bool borrow = false;
    ((std::tie(r[I], borrow) = intx::subc(x[I], y[I], borrow)), ...);
    return borrow;
}

/// Performs a modular subtraction. Requires x < mod and y < mod.
template <typename UintT>
[[gnu::always_inline]] constexpr UintT modsub(
    const UintT& x, const UintT& y, const UintT& mod) noexcept
{
    assert(x < mod);
    assert(y < mod);
    return modsub(x, y, mod, std::make_index_sequence<UintT::num_words>{});
}

// The safegcd values are signed integers, shifted and masked in two's complement (C++20).
// NOLINTBEGIN(*-signed-bitwise)

/// The helpers of modinv_scaled().
/// Its comments describe the algorithm and cite the paper that the § numbers refer to.
namespace safegcd
{
using intx::int128;
using intx::smul;

/// The number of divsteps in a batch, which is also the number of bits of a limb.
constexpr int BATCH = 62;

constexpr uint64_t LIMB_MASK = (uint64_t{1} << BATCH) - 1;

/// A signed integer in limbs of 62 bits, the least significant first. All limbs but the top one
/// are in [0, 2⁶²).
template <size_t N>
using Limbs = std::array<int64_t, N>;

/// The transition matrix of a batch of divsteps scaled by 2⁶² (§12.1):
/// [u v; q r]⋅[f, g] = 2⁶²⋅[f', g'] for the f' and g' after the batch.
/// The row sums |u| + |v| and |q| + |r| are at most 2⁶².
struct TransitionMatrix
{
    int64_t u;
    int64_t v;
    int64_t q;
    int64_t r;
};

/// Runs BATCH divsteps (§8) from delta and the low 62 bits of f and g, f odd.
/// Returns the transition matrix of the batch and the updated delta.
[[gnu::noinline]] constexpr std::pair<TransitionMatrix, int> divsteps(
    int delta, uint64_t f, uint64_t g) noexcept
{
    assert(f % 2 == 1);

    // The matrix of the divsteps so far, scaled by 2ⁱ after i of them:
    // u⋅f₀ + v⋅g₀ = 2ⁱ⋅f and q⋅f₀ + r⋅g₀ = 2ⁱ⋅g.
    int64_t u = 1;
    int64_t v = 0;
    int64_t q = 0;
    int64_t r = 1;
    int left = BATCH;
    while (true)
    {
        // While g is even, a divstep is (δ, f, g) → (1 + δ, f, g/2).
        const auto zeros = std::countr_zero(g | (~uint64_t{0} << left));
        g >>= zeros;
        u <<= zeros;
        v <<= zeros;
        delta += zeros;
        left -= zeros;
        if (left == 0)
            break;

        // For odd g, a divstep is the conditional swap (δ, f, g) → (−δ, g, −f) if δ > 0,
        // followed by the elimination (δ, f, g) → (1 + δ, f, (g + f)/2) (§8.2).
        // neg_g is −g, kept apart to take the negation off the critical path.
        auto neg_g = -g;
        if (delta > 0)
        {
            delta = -delta;
            neg_g = f;
            f = g;
            g = -neg_g;
            std::swap(u, q);
            std::swap(v, r);
            q = -q;
            r = -r;
        }

        // Now δ ≤ 0, so the next 1 − δ divsteps are eliminations, also those for even g.
        // With k = min(1 − δ, left), the first j = min(k, 5) of them add multiplier⋅f to g, for
        // multiplier ≡ −g⋅f⁻¹ (mod 2ʲ), which gives g j trailing zeros for the shift above.
        // f⁻¹ ≡ (3⋅f) ⊕ 2 (mod 2⁵) for all 16 odd residues, so multiplier takes one multiplication.
        const auto k = std::min(1 - delta, left);
        const auto multiplier = (neg_g * ((3 * f) ^ 2)) % (uint64_t{1} << k) % 32;
        g += multiplier * f;
        assert(g % (uint64_t{1} << std::min(k, 5)) == 0);
        q += static_cast<int64_t>(multiplier) * u;
        r += static_cast<int64_t>(multiplier) * v;
    }
    // The matrices T(δ, f, g) of §8.1 have determinant 1/2,
    // so the matrix 2⁶²⋅T⋯T of the batch has determinant 2⁶².
    assert(smul(u, r) - smul(v, q) == int128{uint64_t{1} << BATCH});
    assert(smul(u, u < 0 ? -1 : 1) + smul(v, v < 0 ? -1 : 1) <= int128{uint64_t{1} << BATCH});
    assert(smul(q, q < 0 ? -1 : 1) + smul(r, r < 0 ? -1 : 1) <= int128{uint64_t{1} << BATCH});
    return {{u, v, q, r}, delta};
}

constexpr int64_t low_limb(const int128& x) noexcept
{
    return static_cast<int64_t>(x[0] & LIMB_MASK);
}

/// Computes [f, g] = t⋅[f, g] / 2⁶² for the first size limbs of f and g, with t the matrix of the
/// divsteps of their low limbs: the division is exact and the results fit in size limbs (§8.3).
template <size_t N>
[[gnu::always_inline]] constexpr void update_fg(
    Limbs<N>& f, Limbs<N>& g, size_t size, const TransitionMatrix& t) noexcept
{
    const auto [u, v, q, r] = t;
    auto cf = smul(u, f[0]) + smul(v, g[0]);
    auto cg = smul(q, f[0]) + smul(r, g[0]);
    assert(low_limb(cf) == 0 && low_limb(cg) == 0);
    cf >>= BATCH;
    cg >>= BATCH;
    for (size_t i = 1; i < size; ++i)
    {
        cf += smul(u, f[i]) + smul(v, g[i]);
        cg += smul(q, f[i]) + smul(r, g[i]);
        f[i - 1] = low_limb(cf);
        g[i - 1] = low_limb(cg);
        cf >>= BATCH;
        cg >>= BATCH;
    }
    f[size - 1] = static_cast<int64_t>(cf);
    g[size - 1] = static_cast<int64_t>(cg);
}

/// Computes [vn, rn] = (t⋅[vn, rn] + mod⋅[mv, mr]) / 2⁶², with mv and mr making the division
/// exact. Requires vn and rn in (−2⋅mod, mod), the row sums of t at most 2⁶², and
/// mod_inv⋅mod ≡ 1 (mod 2⁶⁴). The results are in (−2⋅mod, mod).
template <size_t N>
[[gnu::always_inline]] constexpr void update_vr(Limbs<N>& vn, Limbs<N>& rn,
    const TransitionMatrix& t, const Limbs<N>& mod, uint64_t mod_inv) noexcept
{
    const auto [u, v, q, r] = t;

    // Counting negative vn or rn as itself plus mod keeps |u⋅vn + v⋅rn| < 2⁶²⋅mod; subtracting
    // less than 2⁶² multiples of mod then makes the division exact, with results in (−2⋅mod, mod).
    const auto vn_sign = vn[N - 1] >> 63;
    const auto rn_sign = rn[N - 1] >> 63;
    auto mv = (u & vn_sign) + (v & rn_sign);
    auto mr = (q & vn_sign) + (r & rn_sign);
    auto cv = smul(u, vn[0]) + smul(v, rn[0]);
    auto cr = smul(q, vn[0]) + smul(r, rn[0]);

    // Subtract from m the residue modulo 2⁶² that cancels the low limb of c + mod⋅m.
    const auto cancel = [mod_inv](const int128& c, int64_t m) noexcept {
        const auto residue = mod_inv * c[0] + static_cast<uint64_t>(m);
        return m - static_cast<int64_t>(residue & LIMB_MASK);
    };
    mv = cancel(cv, mv);
    mr = cancel(cr, mr);
    cv += smul(mod[0], mv);
    cr += smul(mod[0], mr);
    assert(low_limb(cv) == 0 && low_limb(cr) == 0);
    cv >>= BATCH;
    cr >>= BATCH;
    // TODO(gcc-14): Unroll by the template-dependent count N.
#pragma GCC unroll 8
    for (size_t i = 1; i < N; ++i)
    {
        cv += smul(u, vn[i]) + smul(v, rn[i]) + smul(mod[i], mv);
        cr += smul(q, vn[i]) + smul(r, rn[i]) + smul(mod[i], mr);
        vn[i - 1] = low_limb(cv);
        rn[i - 1] = low_limb(cr);
        cv >>= BATCH;
        cr >>= BATCH;
    }
    vn[N - 1] = static_cast<int64_t>(cv);
    rn[N - 1] = static_cast<int64_t>(cr);
}

/// Splits x into N limbs.
template <size_t N, typename UintT>
constexpr Limbs<N> to_limbs(const UintT& x) noexcept
{
    Limbs<N> r{};
    for (size_t i = 0; i < N; ++i)
        r[i] = static_cast<int64_t>((x >> (i * BATCH))[0] & LIMB_MASK);
    return r;
}

/// Returns the value of the first size limbs of a.
template <typename SintT, size_t N>
constexpr SintT from_limbs(const Limbs<N>& a, size_t size) noexcept
{
    SintT r = a[size - 1];
    for (size_t i = size - 1; i != 0; --i)
        r = (r << BATCH) | SintT{a[i - 1]};
    return r;
}

}  // namespace safegcd

/// Computes scale⋅x⁻¹ % mod, i.e. the modular inverse of x scaled by the given factor.
/// Returns 0 for non-invertible x (including x == 0).
/// Requires an odd mod not less than 3, and both x and scale less than mod.
/// Runs in variable time.
///
/// Implements the safegcd algorithm of D. J. Bernstein and B.-Y. Yang,
/// "Fast constant-time gcd computation and modular inversion", IACR TCHES 2019(3),
/// https://eprint.iacr.org/2019/266 (section and theorem numbers of its 2019-04-13 version).
/// The comments in the function body describe the implementation details.
template <typename UintT>
constexpr UintT modinv_scaled(const UintT& x, const UintT& scale, const UintT& mod) noexcept
{
    // As in §12.1, batches of 62 divsteps run on the low bits, and their transition matrix is
    // then applied to the full values. The code departs from the paper's recip2 (§11) in:
    // 1. It stops at g = 0, not after the divsteps count of Theorem 11.2.
    // 2. A batch does the divsteps of all trailing zeros of g at once, and cancels up to 5 low
    //    bits of g by adding a multiple of f.
    // 3. The inverse is the top-right vₙ of the matrix product, as in recip2, but each batch
    //    updates [vₙ, rₙ] modulo mod and divides it by 2⁶², not by a power of 1/2 at the end.
    // 4. The values are signed integers in 62-bit limbs, and f and g drop a top limb that only
    //    extends the sign.
    // 5. rₙ starts as scale, and the gcd is checked.
    //
    // The first four, and the correction that keeps vₙ and rₙ in (−2⋅mod, mod), follow
    // libsecp256k1's modinv64_var (which cancels up to 6 bits after a swap and 4 otherwise), see
    // https://github.com/bitcoin-core/secp256k1/blob/master/doc/safegcd_implementation.md.

    using namespace safegcd;

    assert((mod & 1) == 1);
    assert(mod >= 3);
    assert(x < mod);
    assert(scale < mod);  // Otherwise rn starts out of its range.

    // f and g are in [−mod, mod], vn and rn in (−2⋅mod, mod): 2 bits more than UintT.
    constexpr auto N = (UintT::num_bits + 2 + BATCH - 1) / BATCH;
    const auto mod_limbs = to_limbs<N>(mod);
    const auto mod_inv = modinv_pow2(mod[0]);

    // (δ, f, g) = divstepⁿ(1, mod, x) (Theorem 11.2), vn⋅x ≡ scale⋅f and rn⋅x ≡ scale⋅g (mod mod).
    int delta = 1;
    auto f = mod_limbs;
    auto g = to_limbs<N>(x);
    Limbs<N> vn{};
    auto rn = to_limbs<N>(scale);
    size_t fg_size = N;  // The limbs of f and g in use, the higher limbs are stale.

    using SintT = intx::sint<UintT::num_bits + 64>;
    [[maybe_unused]] const auto in_fg_range = [&mod](const Limbs<N>& a, size_t size) noexcept {
        const auto value = from_limbs<SintT>(a, size);
        return value + mod >= 0 && value <= mod;
    };
    [[maybe_unused]] const auto in_vr_range = [&mod](const Limbs<N>& a) noexcept {
        const auto value = from_limbs<SintT>(a, N);
        return value + mod + mod > 0 && value < mod;
    };

    // For |f|, |g| < 2ᵈ, d ≥ 46, g = 0 after ⌊(49⋅d + 57)/17⌋ divsteps (Theorem 11.2).
    [[maybe_unused]] constexpr auto ITERATIONS = (49 * UintT::num_bits + 57) / 17;
    for ([[maybe_unused]] unsigned num_divsteps = 0;; num_divsteps += BATCH)
    {
        assert(num_divsteps < ITERATIONS);
        const auto [t, new_delta] =
            divsteps(delta, static_cast<uint64_t>(f[0]), static_cast<uint64_t>(g[0]));
        delta = new_delta;
        update_fg(f, g, fg_size, t);
        assert(in_fg_range(f, fg_size) && in_fg_range(g, fg_size));
        update_vr(vn, rn, t, mod_limbs, mod_inv);
        assert(in_vr_range(vn) && in_vr_range(rn));

        int64_t g_any = 0;
        for (size_t i = 0; i < fg_size; ++i)
            g_any |= g[i];
        if (g_any == 0)
            break;

        // Drop the top limbs of f and g if both are 0 or −1: the limbs below take the sign.
        const auto f_top = f[fg_size - 1];
        const auto g_top = g[fg_size - 1];
        if (fg_size >= 2 && (f_top == 0 || f_top == -1) && (g_top == 0 || g_top == -1))
        {
            f[fg_size - 2] += f_top << BATCH;
            g[fg_size - 2] += g_top << BATCH;
            --fg_size;
        }
    }

    // Now f = ±gcd(x, mod), and vn ≡ ±scale⋅x⁻¹ (mod mod) if the gcd is 1.
    // TODO: For a prime mod the sign of f would do (the gcd is 1, or x = 0 and vn = 0). Specialize,
    //   e.g. with an is_prime template parameter, unless a compile-time ModArith modulus covers it.
    const auto f_value = from_limbs<SintT>(f, fg_size);
    if (f_value != 1 && f_value != -1) [[unlikely]]
        return 0;

    // Move vn from (−2⋅mod, mod) to [0, mod), negated if f = −1.
    auto vn_value = from_limbs<SintT>(vn, N);
    if (vn_value < 0)
        vn_value += mod;
    if (f_value == -1)
        vn_value = -vn_value;
    if (vn_value < 0)
        vn_value += mod;
    assert(vn_value >= 0 && vn_value < mod);
    return static_cast<UintT>(vn_value);
}
// NOLINTEND(*-signed-bitwise)

/// The modular arithmetic operations for an odd modulus.
///
/// The operations take and return values in the internal form, see to_internal().
template <typename UintT>
class ModArith
{
    // The internal form is the Montgomery form aR % mod, where R = 2ᴺ for the N-bit UintT.

    const UintT mod_;  ///< The modulus.

    const UintT r_squared_;  ///< R² % mod.

    /// The modulus inversion, i.e. the number N' such that mod⋅N' = 2⁶⁴-1.
    const uint64_t mod_inv_;

protected:
    /// Compute R² % mod.
    static constexpr UintT compute_r_squared(const UintT& mod) noexcept
    {
        // R is 2^num_bits, R² is 2^(2*num_bits) and needs 2*num_bits+1 bits to represent,
        // rounded to 2*num_bits+64 for intx requirements.
        constexpr auto RR = intx::uint<UintT::num_bits * 2 + 64>{1} << (UintT::num_bits * 2);
        return intx::udivrem(RR, mod).rem;
    }

public:
    constexpr explicit ModArith(const UintT& mod) noexcept
      : mod_{mod}, r_squared_{compute_r_squared(mod)}, mod_inv_{compute_mont_mod_inv(mod)}
    {}

    /// Returns the modulus.
    constexpr const UintT& mod() const noexcept { return mod_; }

    /// Converts a value to the internal form. The value is reduced modulo mod, so it can be any
    /// value of UintT.
    constexpr UintT to_internal(const UintT& x) const noexcept
    {
        // The Montgomery multiplication by R² gives xR²R⁻¹ % mod = xR % mod. R² % mod goes first:
        // the kernel for mod < 2²⁵⁵ limits the first factor.
        return mul(r_squared_, x);
    }

    /// Converts a value in the internal form back to the value in [0, mod).
    constexpr UintT from_internal(const UintT& x) const noexcept
    {
        // The Montgomery multiplication by 1 gives aRR⁻¹ % mod = a % mod.
        return mul(x, 1);
    }

    /// Reduces a value in the internal form to [0, mod): the internal values are there already.
    constexpr UintT reduce(const UintT& x) const noexcept { return x; }

    /// Performs a modular multiplication of values in the internal form.
#ifdef __x86_64__
    // The kernel selection below must fold to a single call.
    [[gnu::always_inline]]
#endif
    constexpr UintT mul(const UintT& x, const UintT& y) const noexcept
    {
        // The Montgomery multiplication: for x = aR and y = bR it computes xyR⁻¹ % mod = abR % mod.
#ifdef __x86_64__
        if constexpr (std::is_same_v<UintT, intx::uint256>)
        {
            if (!std::is_constant_evaluated())
            {
                if (mod_[3] < (uint64_t{1} << 63))
                {
                    assert(x <= -mod_);
                    return mul_mont_256_sparse(x, y, mod_, mod_inv_);
                }
                return mul_mont_256(x, y, mod_, mod_inv_);
            }
        }
#endif

        return mul_mont_generic(x, y, mod_, mod_inv_);
    }

    /// Performs a modular squaring of a value in the internal form.
#ifdef __x86_64__
    [[gnu::always_inline]]
#endif
    constexpr UintT sqr(const UintT& x) const noexcept
    {
        return mul(x, x);
    }

    /// A product of two values: the 2N words, the lowest first.
    using Wide = std::array<uint64_t, 2 * UintT::num_words>;

    /// Sets t to the product x⋅y.
    [[gnu::always_inline]] static constexpr void umul(
        Wide& t, const UintT& x, const UintT& y) noexcept
    {
        constexpr auto S = UintT::num_words;
        const std::span<const uint64_t, S> xs{&x[0], S};
        const std::span<uint64_t, 2 * S> ts{t};
        t[S] = crypto::mul(ts.first(S), xs, y[0]);
        for (size_t i = 1; i != S; ++i)
            t[S + i] = addmul(ts.subspan(i, S), ts.subspan(i, S), xs, y[i]);
    }

    /// Sets the high half of t to the Montgomery reduction t⋅R⁻¹ mod mod: for the product t of
    /// values in the internal form, the internal form of their product. Requires t < mod⋅R.
    /// Clobbers the low half of t.
    [[gnu::always_inline]] constexpr void redc(Wide& t) const noexcept
    {
        constexpr auto S = UintT::num_words;
        const std::span<const uint64_t, S> ms{&mod_[0], S};
        const std::span<uint64_t, 2 * S> ts{t};
        bool carry = false;
        for (size_t i = 0; i != S; ++i)
        {
            const auto c = addmul(ts.subspan(i, S), ts.subspan(i, S), ms, t[i] * mod_inv_);
            std::tie(t[S + i], carry) = intx::addc(t[S + i], c, carry);
        }

        // The sum (t + q⋅mod) / R is below 2⋅mod.
        const auto r = final_sub(ts.template last<S>(), carry, mod_, std::make_index_sequence<S>{});
        std::copy_n(&r[0], S, &t[S]);
    }

    /// Performs a modular addition.
#ifdef __x86_64__
    [[gnu::always_inline]]
#endif
    constexpr UintT add(const UintT& x, const UintT& y) const noexcept
    {
        // Using generic procedure is fine for Montgomery forms.
        return modadd(x, y, mod_);
    }

    /// Performs a modular subtraction.
#ifdef __x86_64__
    [[gnu::always_inline]]
#endif
    constexpr UintT sub(const UintT& x, const UintT& y) const noexcept
    {
        // Using generic procedure is fine for Montgomery forms.
        return modsub(x, y, mod_);
    }

    /// Computes 9x + y of values in the internal form.
    [[gnu::always_inline]] constexpr UintT mul9_add(const UintT& x, const UintT& y) const noexcept
    {
        return modmuladd9(x, y, mod_);
    }

    /// Computes 9x − y of values in the internal form.
    [[gnu::always_inline]] constexpr UintT mul9_sub(const UintT& x, const UintT& y) const noexcept
    {
        return modmuladd9(x, mod_ - y, mod_);
    }

    /// Computes the modular inverse of a value in the internal form.
    /// Returns 0 for non-invertible x (including x == 0).
    constexpr UintT inv(const UintT& x) const noexcept
    {
        // The input XR would invert to X⁻¹R⁻¹, so scaling by R² gives the expected Montgomery
        // form X⁻¹R at no extra cost.
        return modinv_scaled(x, r_squared_, mod_);
    }
};

/// Computes r0 = x0⋅y0 − x1⋅y1 and r1 = x0⋅y1 + x1⋅y0, the coefficients of the product
/// (x0 + x1⋅u)⋅(y0 + y1⋅u) for u² = −1, of values in the internal form of the arithmetic fp, with
/// one Montgomery reduction per coefficient. The method is Algorithm 2 with Option 2 from
/// D. F. Aranha et al., "Faster Explicit Formulas for Computing Pairings over Ordinary Curves",
/// ePrint 2010/526. Requires the modulus M < 2²⁵⁴ and the values in the internal range of fp:
/// below M, or below 2M for a lazy arithmetic. The results are in the same range and may alias the
/// arguments.
template <typename A>
[[gnu::always_inline]] constexpr void mul_complex(const A& fp, intx::uint256& r0, intx::uint256& r1,
    const intx::uint256& x0, const intx::uint256& x1, const intx::uint256& y0,
    const intx::uint256& y1) noexcept
{
    using Wide = A::Wide;
    constexpr auto WORDS = std::make_index_sequence<8>{};
    const auto& m = fp.mod();
    assert(m < intx::uint256{1} << 254);

    Wide a{};
    fp.umul(a, x0, y0);
    Wide b{};
    fp.umul(b, x1, y1);

    // Unlike in the method, the values may be below 2M, not M. Still, a − b is in (−4M², 4M²), and
    // adding M⋅2²⁵⁶ if negative (Option 2) keeps it below M⋅2²⁵⁶, as 4M < 2²⁵⁶.
    Wide d{};
    const auto mask = uint64_t{0} - sub(d, a, b, WORDS);
    add(d, d, {0, 0, 0, 0, m[0] & mask, m[1] & mask, m[2] & mask, m[3] & mask}, WORDS);
    fp.redc(d);

    // The sums below 4M fit without a reduction. Then (x0 + x1)⋅(y0 + y1) − a − b = x0⋅y1 + x1⋅y0
    // is below 8M² < 2M⋅2²⁵⁶, so its reduction is below 3M: unlike in the method, reduce() follows,
    // to bring it below 2M. With the values below M, it is below 2M² < M⋅2²⁵⁶ and its reduction
    // below M.
    Wide s{};
    add(s, a, b, WORDS);
    Wide e{};
    fp.umul(e, x0 + x1, y0 + y1);
    sub(e, e, s, WORDS);
    fp.redc(e);

    // The results are output parameters: GCC 15 copies a returned pair with 16-byte loads, which
    // miss the store forwarding from the 8-byte stores of its words.
    r0 = {d[4], d[5], d[6], d[7]};
    r1 = fp.reduce({e[4], e[5], e[6], e[7]});
}
}  // namespace evmone::crypto
