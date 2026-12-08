// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2025 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "modexp.hpp"
#include "modarith.hpp"
#include "mulmod.hpp"
#include <bit>
#include <memory_resource>
#include <ranges>

using namespace intx;

namespace evmone::crypto
{
namespace
{
/// Adds y to x: x[] += y[]. The result is truncated to the size of x. Returns the carry bit.
constexpr bool add(std::span<uint64_t> x, std::span<const uint64_t> y) noexcept
{
    assert(x.size() >= y.size());

    bool carry = false;
    for (size_t i = 0; i < y.size(); ++i)
        std::tie(x[i], carry) = addc(x[i], y[i], carry);
    for (size_t i = y.size(); carry && i < x.size(); ++i)
        std::tie(x[i], carry) = addc(x[i], uint64_t{0}, carry);
    return carry;
}

/// Computes multiplication of x times y and truncates the result to the size of r:
/// r[] = x[] * y[].
constexpr void mul(
    std::span<uint64_t> r, std::span<const uint64_t> x, std::span<const uint64_t> y) noexcept
{
    INTX_REQUIRE(!x.empty());
    INTX_REQUIRE(!y.empty());
    INTX_REQUIRE(r.size() >= std::max(x.size(), y.size()));
    INTX_REQUIRE(r.size() <= x.size() + y.size());  // No tail zeroing: r may truncate, not exceed.

    // Ensure y is the shorter one to simplify the implementation and to have shorter outer loop.
    if (x.size() < y.size())
        std::swap(x, y);

    // First iteration: use mul (not addmul) since r is uninitialized.
    const auto hi0 = crypto::mul(r.first(x.size()), x, y[0]);
    if (r.size() > x.size())
        r[x.size()] = hi0;

    // Growing phase: each iteration produces a new high word at r[j + x.size()].
    const auto hi_iters = std::min(y.size(), r.size() - x.size());
    for (size_t j = 1; j < hi_iters; ++j)
        r[j + x.size()] = addmul(r.subspan(j, x.size()), r.subspan(j, x.size()), x, y[j]);

    // Truncating phase: product is wider than r, discard high words.
    for (size_t j = std::max(hi_iters, size_t{1}); j < y.size(); ++j)
        addmul(r.subspan(j), r.subspan(j), x.first(r.size() - j), y[j]);
}

/// Trims a little-endian word array to significant words.
template <typename T>
constexpr std::span<T> trim(std::span<T> x) noexcept
{
    const auto it = std::ranges::find_if(x.rbegin(), x.rend(), [](auto w) { return w != 0; });
    return x.first(static_cast<size_t>(std::ranges::distance(it, x.rend())));
}

/// Loads big-endian bytes into little-endian uint64 words.
/// Returns a subspan trimmed to significant (non-zero) words.
std::span<uint64_t> load(std::span<uint64_t> storage, std::span<const uint8_t> data) noexcept
{
    const auto r_bytes = std::as_writable_bytes(storage);
    assert(r_bytes.size() >= data.size());
    const auto padding = r_bytes.size() - data.size();

    // Copy data right-aligned in the output buffer, zero-fill the leading padding.
    std::ranges::fill(r_bytes.first(padding), std::byte{0});
    std::ranges::copy(std::as_bytes(data), r_bytes.subspan(padding).begin());

    // Convert from big-endian byte layout to little-endian words:
    // reverse word order and byte-swap each word.
    std::ranges::reverse(storage);
    for (auto& w : storage)
        w = bswap(w);

    return trim(storage);
}

/// Stores little-endian uint64 words to big-endian bytes.
void store(std::span<uint8_t> r, std::span<const uint64_t> words) noexcept
{
    static_assert(
        std::endian::native == std::endian::little, "modexp store() requires little-endian host");
    // Write full byteswapped words from the end (the least significant word first).
    size_t w = 0;
    auto pos = r.size();
    for (; w < words.size() && pos >= 8; ++w)
    {
        pos -= 8;
        const auto word = bswap(words[w]);
        std::memcpy(&r[pos], &word, 8);
    }

    // Handle remaining partial bytes at the beginning.
    // Assumes little-endian host: after bswap, high-order bytes of the BE value
    // are at the end of the word's memory representation.
    if (w < words.size() && pos > 0)
    {
        const auto word = bswap(words[w]);
        std::memcpy(r.data(), reinterpret_cast<const uint8_t*>(&word) + (8 - pos), pos);
        pos = 0;
    }

    // Zero-fill leading padding.
    std::ranges::fill(r.subspan(0, pos), uint8_t{0});
}

/// Right-shifts a little-endian word array by k bits.
/// Returns a subspan trimmed to significant (non-zero) words.
std::span<const uint64_t> shr(
    std::span<uint64_t> r, std::span<const uint64_t> x, unsigned k) noexcept
{
    const auto n = x.size();
    assert(r.size() >= n);
    assert(k < n * 64);
    const auto word_shift = k / 64;
    const auto bit_shift = k % 64;

    // Shift words. std::copy requires d_first ∉ [first, last).
    // When word_shift == 0 and r aliases x, it would be a self-copy — skip it.
    if (word_shift != 0 || r.data() != x.data())
        std::ranges::copy(x.subspan(word_shift), r.begin());
    std::ranges::fill(r.subspan(n - word_shift), uint64_t{0});

    // Shift remaining bits in place.
    if (bit_shift != 0)
    {
        for (size_t i = 0; i < n - word_shift - 1; ++i)
            r[i] = (r[i] >> bit_shift) | (r[i + 1] << (64 - bit_shift));
        r[n - word_shift - 1] >>= bit_shift;
    }

    return trim(r.first(n));
}

/// Result of loading the modulus: the odd part, trailing zero count, and total word size.
struct ModLoad
{
    std::span<const uint64_t> mod_odd;  ///< Trimmed odd part (shifted in-place).
    unsigned mod_tz;                    ///< Total trailing zero bits (0 = odd modulus).
    size_t mod_size;                    ///< Total significant word count of the modulus.
};

/// Loads modulus from big-endian bytes and extracts the odd part.
/// The odd part is shifted in-place within the storage buffer.
ModLoad load_mod(std::span<uint64_t> storage, std::span<const uint8_t> data) noexcept
{
    const auto top = load(storage, data);
    INTX_REQUIRE(!top.empty());  // Modulus of zero must be handled outside.

    // Find first non-zero word from bottom.
    const auto it = std::ranges::find_if(top, [](auto w) { return w != 0; });
    // Always found: top is trimmed so top.back() != 0.

    const auto tz_words = static_cast<size_t>(it - top.begin());
    const auto bit_shift = static_cast<unsigned>(std::countr_zero(*it));
    // tz_words * 64 fits in unsigned: overflow requires >512MB trailing zeros which
    // costs ~50Mx the block gas limit (pre-Osaka) or is impossible (post-Osaka, 1KB).
    const auto mod_tz = static_cast<unsigned>(tz_words * 64 + bit_shift);
    assert(mod_tz == tz_words * 64 + bit_shift);  // No overflow.

    if (mod_tz == 0)
        return {top, 0, top.size()};

    // Right-shift in-place to extract the odd part.
    return {shr(storage, top, mod_tz), mod_tz, top.size()};
}


/// Computes the remainder of u[] / d[] in place with Knuth's Algorithm D (TAOCP vol. 2, 4.3.1),
/// where d[] = ~dnot[] has the most significant bit set. The remainder replaces the d.size()
/// lowest words of u[], the quotient is discarded.
/// Requires dnot.size() ≥ 3 and u.size() > dnot.size().
void udivrem_knuth(std::span<uint64_t> u, std::span<const uint64_t> dnot) noexcept
{
    INTX_REQUIRE(dnot.size() >= 3);
    INTX_REQUIRE(u.size() > dnot.size());
    assert((dnot.back() >> 63) == 0);

    const auto dlen = dnot.size();
    const auto d1 = ~dnot[dlen - 1];
    const auto d0 = ~dnot[dlen - 2];
    const auto divisor = uint128{d0, d1};
    const auto reciprocal = intx::reciprocal_3by2(divisor);
    constexpr auto QHAT_MAX = ~uint64_t{0};

    // The product q⋅d is subtracted from the words of u as the addition of q⋅~d + q:
    // x - q⋅d = x + q⋅~d + q - q⋅2⁶⁴ᵏ for k words, where the carry word of the addition is
    // at most q.
    for (size_t j = u.size() - dlen - 1; true; --j)
    {
        const auto u2 = u[j + dlen];
        const auto u1 = u[j + dlen - 1];
        const auto u0 = u[j + dlen - 2];

        if (u2 == d1 && u1 == d0) [[unlikely]]  // The quotient digit estimate overflows.
        {
            const auto carry = addmul_row(u.subspan(j, dlen), dnot, QHAT_MAX, QHAT_MAX);
            u[j + dlen] = u2 + carry - QHAT_MAX;
        }
        else
        {
            const auto [qhat, rhat] = intx::udivrem_3by2(u2, u1, u0, divisor, reciprocal);

            // The two top words of the divisor are subtracted using the remainder rhat.
            const auto k = dlen - 2;
            const auto overflow = qhat - addmul_row(u.subspan(j, k), dnot.first(k), qhat, qhat);
            bool borrow{};
            std::tie(u[j + k], borrow) = subc(rhat[0], overflow);
            std::tie(u[j + k + 1], borrow) = subc(rhat[1], borrow);

            if (borrow) [[unlikely]]  // The quotient digit was 1 too large: add d back.
            {
                bool carry = false;
                for (size_t i = 0; i != k + 1; ++i)
                    std::tie(u[j + i], carry) = addc(u[j + i], ~dnot[i], carry);
                u[j + k + 1] += d1 + carry;
            }
        }

        if (j == 0)
            break;
    }
}

/// Computes r[] = u[] % d[] (remainder only).
/// The d[] must be non-zero. The r[] size must be >= num significant words in d[].
/// Scratch space required: u.size() + d.size() + 1 words.
void rem(std::span<uint64_t> r, std::span<const uint64_t> u, std::span<const uint64_t> d,
    std::span<uint64_t> scratch) noexcept
{
    INTX_REQUIRE(!d.empty());
    INTX_REQUIRE(!u.empty());
    INTX_REQUIRE(d.back() != 0);
    INTX_REQUIRE(u.back() != 0);
    INTX_REQUIRE(r.size() >= d.size());
    INTX_REQUIRE(u.size() > d.size());  // Because used only for to-Montgomery conversion.
    assert(scratch.size() >= u.size() + d.size() + 1);

    // intx normalizes the operands itself. The quotient is unused but needs storage.
    if (d.size() == 1)
    {
        r[0] = intx::internal::udivrem_by1(scratch.first(u.size()), u, d[0]);
        std::ranges::fill(r.subspan(1), uint64_t{0});
        return;
    }
    if (d.size() == 2)
    {
        const auto rem2 =
            intx::internal::udivrem_by2(scratch.first(u.size() - 1), u, uint128{d[0], d[1]});
        r[0] = rem2[0];
        r[1] = rem2[1];
        std::ranges::fill(r.subspan(2), uint64_t{0});
        return;
    }

    // Layout: un[u.size()+1] | dn[d.size()]
    auto un = scratch.subspan(0, u.size() + 1);
    const auto dn = scratch.subspan(u.size() + 1, d.size());

    // Normalize: left-shift both u and d so that the MSB of d's top word is set.
    const auto shift = static_cast<unsigned>(std::countl_zero(d.back()));

    un.back() = 0;  // Only the extra top word needs zeroing; the rest is set by normalization.

    if (shift != 0)
    {
        for (size_t i = d.size() - 1; i != 0; --i)
            dn[i] = (d[i] << shift) | (d[i - 1] >> (64 - shift));
        dn[0] = d[0] << shift;

        // Normalize numerator into un.
        un[u.size()] = u.back() >> (64 - shift);
        for (size_t i = u.size() - 1; i != 0; --i)
            un[i] = (u[i] << shift) | (u[i - 1] >> (64 - shift));
        un[0] = u[0] << shift;
    }
    else
    {
        std::ranges::copy(d, dn.begin());
        std::ranges::copy(u, un.begin());
    }

    // Shrink off the extra top word if it is not significant for the normalized numerator.
    if (un.back() == 0 && un[un.size() - 2] < dn.back())
        un = un.first(un.size() - 1);

    assert(un.size() > dn.size());  // Not possible in the current usage.

    // Knuth's algorithm with the complemented divisor.
    for (auto& w : dn)
        w = ~w;
    udivrem_knuth(un, dn);

    assert(shift < 64);  // Normalization shift is sub-word.
    shr(r.first(dn.size()), un.first(dn.size()), shift);
    std::ranges::fill(r.subspan(dn.size()), uint64_t{0});
}

/// Represents the exponent value of the modular exponentiation operation.
///
/// This is a view type of the big-endian bytes representing the bits of the exponent.
class Exponent
{
    std::span<const uint8_t> bytes_;  ///< Big-endian bytes with the leading zeros trimmed.

public:
    explicit Exponent(std::span<const uint8_t> bytes) noexcept
      : bytes_{std::ranges::find_if(bytes, [](auto x) { return x != 0; }), bytes.end()}
    {}

    /// Returns true for the exponent of zero.
    [[nodiscard]] bool empty() const noexcept { return bytes_.empty(); }

    /// The number of significant bits of the exponent. Must not be empty.
    [[nodiscard]] size_t bit_width() const noexcept
    {
        assert(!empty());
        return static_cast<size_t>(std::bit_width(bytes_.front())) + (bytes_.size() - 1) * 8;
    }

    /// Returns the bit value of the exponent at the given index, counting from the least
    /// significant bit (e[0] is the bottom bit, e[bit_width() - 1] is the top bit, always set).
    [[nodiscard]] bool operator[](size_t index) const noexcept
    {
        // TODO: Replace this with a custom iterator type.
        const auto byte_index = index / 8;
        const auto bit_index = index % 8;
        const auto byte = bytes_[bytes_.size() - 1 - byte_index];
        const auto bit = (byte >> bit_index) & 1;
        return bit != 0;
    }

    /// Returns bits [lo, hi] as an integer, the bit at hi being the most significant.
    /// The range must span at most 8 bits, so it covers at most two adjacent bytes.
    [[nodiscard]] size_t window(size_t lo, size_t hi) const noexcept
    {
        assert(lo <= hi && hi - lo < 8);
        const auto byte_index = bytes_.size() - 1 - lo / 8;
        auto bytes = size_t{bytes_[byte_index]};
        if (byte_index != 0)  // Prepend the next more significant byte if there is one.
            bytes |= size_t{bytes_[byte_index - 1]} << 8;
        return (bytes >> (lo % 8)) & ((size_t{1} << (hi + 1 - lo)) - 1);
    }

    /// Returns the widest window of at most w bits ending at bit hi, which must be set, with the
    /// trailing zero bits trimmed off: the window value, which is odd, and the index of its lowest
    /// bit.
    [[nodiscard]] std::pair<size_t, size_t> odd_window(size_t hi, unsigned w) const noexcept
    {
        const auto lo = hi + 1 >= w ? hi + 1 - w : size_t{0};
        const auto v = window(lo, hi);
        const auto tz = static_cast<size_t>(std::countr_zero(v));  // v != 0: bit hi is set.
        return {v >> tz, lo + tz};
    }

    /// Returns the window of odd_window() at the highest set bit below pos, or {0, 0} if there is
    /// none. Requires pos > 0.
    [[nodiscard]] std::pair<size_t, size_t> next_window(size_t pos, unsigned w) const noexcept
    {
        auto hi = pos - 1;
        while (hi != 0 && !(*this)[hi])
            --hi;
        return (*this)[hi] ? odd_window(hi, w) : std::pair<size_t, size_t>{};
    }
};

/// Maximum window width of the sliding-window exponentiation.
constexpr unsigned MAX_WINDOW_WIDTH = 5;
static_assert(MAX_WINDOW_WIDTH <= 8, "Exponent::window() covers at most two adjacent bytes");

/// Number of precomputed base odd powers for the max width windowed method.
constexpr size_t MAX_PRECOMPUTED = size_t{1} << (MAX_WINDOW_WIDTH - 1);

/// Selects the sliding-window width from the exponent bit length.
constexpr unsigned window_width(size_t exp_bits) noexcept
{
    // Break-even points for a random exponent, where the table's extra multiply stops being
    // repaid: 2^(w-1) / (1/(w+1) - 1/(w+2)) = 6, 24, 80, 240. Each narrower width is kept
    // one bit longer, which measures better on the sparse small exponents seen in practice.
    if (exp_bits <= 7)
        return 1;
    if (exp_bits <= 25)
        return 2;
    if (exp_bits <= 81)
        return 3;
    if (exp_bits <= 241)
        return 4;
    return MAX_WINDOW_WIDTH;
}

/// Computes result[] = base[]^exp % mod[] for odd mod[] (mod[0] % 2 != 0).
/// Scratch space required: (MAX_PRECOMPUTED + 3)*mod.size() + 3*base.size() + 2 words.
void modexp_odd(std::span<uint64_t> result, std::span<const uint64_t> base, Exponent exp,
    std::span<const uint64_t> mod, std::span<uint64_t> scratch) noexcept
{
    INTX_REQUIRE(!mod.empty() && mod.back() != 0);    // mod must be trimmed.
    INTX_REQUIRE(!base.empty() && base.back() != 0);  // base must be trimmed.
    INTX_REQUIRE(result.size() == mod.size());
    INTX_REQUIRE(!exp.empty());

    const auto n = mod.size();
    const auto mod_inv = -modinv_pow2(mod[0]);
    const auto exp_bits = exp.bit_width();

    const auto w = window_width(exp_bits);
    const auto table_size = size_t{1} << (w - 1);

    // Layout: u[n + base.size()] | table[MAX_PRECOMPUTED*n]
    //       | rem_scratch[2*n + 2*base.size() + 2].
    // u and rem_scratch are dead after the to-Montgomery conversion; u's first n words are
    // then reused as the exponentiation double-buffer.
    assert(scratch.size() >= (MAX_PRECOMPUTED + 3) * n + 3 * base.size() + 2);
    const auto u = scratch.subspan(0, n + base.size());
    const auto table = scratch.subspan(n + base.size(), MAX_PRECOMPUTED * n);
    const auto base_mont = table.first(n);
    const auto rem_scratch =
        scratch.subspan(n + base.size() + MAX_PRECOMPUTED * n, 2 * n + 2 * base.size() + 2);

    // Compute base_mont = table[0] = (base * R) % mod, where R = 2^(n*64).
    // The numerator u = base << (n*64): base in the upper words, lower n words are zero.
    std::ranges::fill(u.first(n), uint64_t{0});  // Lower n words of u must be zero.
    std::ranges::copy(base, u.subspan(n).begin());
    rem(base_mont, u, mod, rem_scratch);

    // Double-buffer exponentiation loop.
    auto r_cur = result;
    auto r_tmp = u.first(n);
    const auto amm = [mod, mod_inv](std::span<uint64_t> r, std::span<const uint64_t> x,
                         std::span<const uint64_t> y) noexcept {
        mul_amm(r.data(), x.data(), y.data(), mod.data(), mod_inv, mod.size());
    };

    // base_mont^v, for odd v.
    const auto precomputed = [table, n](
                                 size_t v) noexcept { return table.subspan((v / 2) * n, n); };

    // Fill the precomputed table (precomputed(1) is already set).
    if (table_size > 1)
    {
        amm(r_tmp, precomputed(1), precomputed(1));  // r_tmp = base_mont^2.
        for (size_t v = 3; v < 2 * table_size; v += 2)
            amm(precomputed(v), precomputed(v - 2), r_tmp);
    }

    // The top bit is always set, so the first window ends there and is loaded directly.
    auto [v_top, pos] = exp.odd_window(exp_bits - 1, w);
    std::ranges::copy(precomputed(v_top), r_cur.begin());

    while (pos != 0)
    {
        // Square for each bit down to the next window and its bits, then multiply by its value.
        // Without a set bit left, only square. For 4 words the squarings are a single call.
        const auto [v, lo] = exp.next_window(pos, w);
        if (n == 4)
            sqr_n_amm_256(r_cur.data(), r_cur.data(), pos - lo, mod.data(), mod_inv);
        else
        {
            for (auto b = lo; b != pos; ++b)
            {
                amm(r_tmp, r_cur, r_cur);
                std::swap(r_cur, r_tmp);
            }
        }
        if (v != 0)
        {
            amm(r_tmp, r_cur, precomputed(v));
            std::swap(r_cur, r_tmp);
        }
        pos = lo;
    }

    // Convert from Montgomery form: r_cur⋅R⁻¹ % mod, which the reduction may leave equal to mod.
    redc(r_cur.data(), mod.data(), mod_inv, n);

    // If the result ended up in scratch, copy to result.
    if (r_cur.data() != result.data())
        std::ranges::copy(r_cur, result.begin());

    // Reduce if necessary: the reduction can produce r = mod.
    if (!less(result, mod))
        sub(result, mod);
    assert(less(result, mod));
}

/// Trims the multi-word number x[] to k bits.
void mask_pow2(std::span<uint64_t> x, unsigned k) noexcept
{
    assert(k != 0);
    assert(x.size() == (k + 63) / 64);
    // This implementation assumes the x.size() matches the k so we always mask the top word.
    // For k % 64 == 0, we don't mask anything.
    x.back() &= ~uint64_t{0} >> (-k % 64);
}

/// Computes x[] * y[] mod 2^(64N).
template <size_t N>
[[gnu::always_inline]] inline std::array<uint64_t, N> mul_lo(
    const std::array<uint64_t, N>& x, const std::array<uint64_t, N>& y) noexcept
{
    std::array<uint64_t, N> r;  // NOLINT(*-pro-type-member-init)
    uint64_t c = 0;
#pragma GCC unroll 4
    for (size_t j = 0; j != N; ++j)
        std::tie(c, r[j]) = addmul(0, x[j], y[0], c);
#pragma GCC unroll 4
    for (size_t i = 1; i != N; ++i)
    {
        c = 0;
#pragma GCC unroll 4
        for (size_t j = 0; i + j != N; ++j)
            std::tie(c, r[i + j]) = addmul(r[i + j], x[j], y[i], c);
    }
    return r;
}

/// Computes x[]^2 mod 2^(64N).
template <size_t N>
[[gnu::always_inline]] inline std::array<uint64_t, N> sqr_lo(
    const std::array<uint64_t, N>& x) noexcept
{
    // The cross products x[i]⋅x[j] for i < j, doubled, then the squares x[i]².
    std::array<uint64_t, N> r{};
#pragma GCC unroll 4
    for (size_t i = 0; i + 1 < N; ++i)
    {
        uint64_t c = 0;
#pragma GCC unroll 4
        for (size_t j = i + 1; i + j < N; ++j)
            std::tie(c, r[i + j]) = addmul(r[i + j], x[i], x[j], c);
    }
    bool carry = false;
#pragma GCC unroll 4
    for (size_t i = 1; i != N; ++i)
        std::tie(r[i], carry) = addc(r[i], r[i], carry);
    carry = false;
#pragma GCC unroll 4
    for (size_t i = 0; i < N; i += 2)
    {
        const auto p = umul(x[i / 2], x[i / 2]);
        std::tie(r[i], carry) = addc(r[i], p[0], carry);
        if (i + 1 < N)
            std::tie(r[i + 1], carry) = addc(r[i + 1], p[1], carry);
    }
    return r;
}

/// Computes r[] = r[]^e % 2^(64N) for r[] of N words with the sliding window, where e is the low
/// num_bits bits of exp, the top one set.
template <size_t N>
void modexp_pow2_fixed(std::span<uint64_t> r, Exponent exp, size_t num_bits) noexcept
{
    assert(r.size() == N);
    const auto w = window_width(num_bits);

    // base^v for odd v at the index v / 2.
    std::array<std::array<uint64_t, N>, MAX_PRECOMPUTED> table;  // NOLINT(*-pro-type-member-init)
    std::ranges::copy(r, table[0].begin());
    if (w > 1)
    {
        const auto base2 = sqr_lo(table[0]);
        for (size_t i = 1; i != size_t{1} << (w - 1); ++i)
            table[i] = mul_lo(table[i - 1], base2);
    }

    auto [v_top, pos] = exp.odd_window(num_bits - 1, w);
    auto x = table[v_top / 2];
    while (pos != 0)
    {
        const auto [v, lo] = exp.next_window(pos, w);
        for (auto b = lo; b != pos; ++b)
            x = sqr_lo(x);
        if (v != 0)
            x = mul_lo(x, table[v / 2]);
        pos = lo;
    }
    std::ranges::copy(x, r.begin());
}

/// Computes r[] = base[]^exp % 2^k.
/// Only the low-order words matching the k bits of the base are used.
/// Also, the same amount of the result words are produced. The rest is not modified.
/// Scratch space required: (k + 63) / 64 words.
void modexp_pow2(std::span<uint64_t> r, std::span<const uint64_t> base, Exponent exp, unsigned k,
    std::span<uint64_t> scratch) noexcept
{
    INTX_REQUIRE(k != 0);                             // Modulus of 1 should be covered as "odd".
    INTX_REQUIRE(!exp.empty());                       // Exponent of zero must be handled outside.
    INTX_REQUIRE(!base.empty() && base.back() != 0);  // base must be trimmed.
    INTX_REQUIRE(r.data() != base.data());            // No in-place operation.

    const size_t num_pow2_words = (k + 63) / 64;
    assert(r.size() >= num_pow2_words);
    assert(scratch.size() >= num_pow2_words);

    auto r_k = r.subspan(0, num_pow2_words);
    auto tmp = scratch.subspan(0, num_pow2_words);

    const auto base_k = base.subspan(0, std::min(base.size(), num_pow2_words));

    // The full exponent is not needed: base^exp % 2^k collapses to 0 for an even base
    // and depends only on a bounded number of the low exponent bits for an odd one.
    auto num_bits = exp.bit_width();
    if ((base[0] & 1) == 0)  // base[0] is the least significant word, i.e. the base parity.
    {
        // For an even base the result is 0 once exp >= k. The bit width comparison is a
        // sufficient condition: exp >= 2^(num_bits - 1) >= 2^bit_width(k) > k.
        if (num_bits > static_cast<unsigned>(std::bit_width(k)))
        {
            std::ranges::fill(r_k, uint64_t{0});
            return;
        }
    }
    else
    {
        // An odd base satisfies base^λ ≡ 1 (mod 2^k), so base^exp ≡ base^(exp mod λ), which
        // is the low period_bits of the exponent.
        // λ is the Carmichael function: λ(2ᵏ) = 2ᵏ⁻² if k > 2 else 2ᵏ⁻¹.
        if (const auto period_bits = k > 2 ? k - 2 : k - 1; num_bits > period_bits)
        {
            // Trim the leading zero bits of the reduced exponent.
            num_bits = period_bits;
            while (num_bits != 0 && !exp[num_bits - 1])
                --num_bits;

            if (num_bits == 0)  // The exponent is reduced to 0 and base^0 % 2^k == 1.
            {
                std::ranges::fill(r_k, uint64_t{0});
                r_k[0] = 1;
                return;
            }
        }
    }

    const auto [_, pad] = std::ranges::copy(base_k, r_k.begin());
    std::ranges::fill(std::span{pad, r_k.end()}, uint64_t{0});

    switch (num_pow2_words)
    {
    case 1:
    {
        // The binary method with plain multiplications.
        const auto b = r_k[0];
        auto x = b;
        for (auto i = num_bits - 1; i != 0; --i)
        {
            x *= x;
            if (exp[i - 1])
                x *= b;
        }
        r_k[0] = x;
        break;
    }
    case 2:
        modexp_pow2_fixed<2>(r_k, exp, num_bits);
        break;
    case 3:
        modexp_pow2_fixed<3>(r_k, exp, num_bits);
        break;
    case 4:
        modexp_pow2_fixed<4>(r_k, exp, num_bits);
        break;
    default:
        for (auto i = num_bits - 1; i != 0; --i)
        {
            mul(tmp, r_k, r_k);
            std::swap(r_k, tmp);

            if (exp[i - 1])
            {
                mul(tmp, r_k, base_k);
                std::swap(r_k, tmp);
            }
        }
    }

    mask_pow2(r_k, k);

    // r_k may point to scratch. Copy back to the result buffer if needed.
    if (r_k.data() != r.data())
        std::ranges::copy(r_k, r.begin());
}

/// Computes modular inversion of the multi-word number x[] modulo 2^(r.size() * 64).
/// Scratch space required: 2 * r.size() words.
void modinv_pow2(
    std::span<uint64_t> r, std::span<const uint64_t> x, std::span<uint64_t> scratch) noexcept
{
    INTX_REQUIRE(!x.empty() && (x[0] & 1) != 0);  // x must be odd.
    INTX_REQUIRE(!r.empty());
    assert(scratch.size() >= 2 * r.size());

    r[0] = crypto::modinv_pow2(x[0]);              // Good start: 64 correct bits.
    std::ranges::fill(r.subspan(1), uint64_t{0});  // Zero the rest for correct final subtraction.

    // Newton-Raphson iteration for modular inverse: inv' = inv * (2 - x * inv).
    // Rearranged as: inv' = 2 * inv - x * inv^2, which avoids the (2 - x) negation helper
    // and computes the result directly into r (no copy needed).
    // Each iteration doubles the number of correct bits. See modinv_pow2().
    for (size_t i = 1; i < r.size(); i *= 2)
    {
        // We have i-word correct inverse in r[0..i). Double the precision to n = min(2i, r.size()).
        const auto n = std::min(i * 2, r.size());
        assert(n > i);
        const auto t1 = scratch.subspan(0, n);
        const auto t2 = scratch.subspan(n, n);

        const auto inv = r.first(i);
        mul(t1, inv, inv);                            // t1 = inv^2
        mul(t2, t1, x.first(std::min(n, x.size())));  // t2 = inv^2 * x, x clamped to n words.
        r[i] = uint64_t{add(inv, inv)};               // r[0..i+1) = 2 * inv, carry into r[i]
        sub(r.first(n), t2);                          // r[0..n) = 2 * inv - x * inv^2
    }
}

}  // namespace

void modexp(std::span<const uint8_t> base_bytes, std::span<const uint8_t> exp_bytes,
    std::span<const uint8_t> mod_bytes, uint8_t* output) noexcept
{
    const Exponent exp{exp_bytes};

    const auto declared_base_size = (base_bytes.size() + 7) / 8;
    const auto declared_mod_size = (mod_bytes.size() + 7) / 8;

    // Bump allocator for all working memory (values + scratch).
    // Stack buffer covers inputs up to the EIP-7823 limit (1024 bytes).
    // Capacity: values[b+2m] + op scratch[(MAX_PRECOMPUTED+3)m+3b+2] + CRT[m+2]
    //           = 4b + (MAX_PRECOMPUTED+6)m + 4 words.
    // The worst case is an even modulus with 1 trailing zero bit (odd_size=m, pow2_size=1).
    static constexpr size_t MAX_SIZE = 1024 / sizeof(uint64_t);  // EIP-7823
    static constexpr size_t STACK_CAPACITY = 4 * MAX_SIZE + (6 + MAX_PRECOMPUTED) * MAX_SIZE + 4;
    alignas(uint64_t) std::byte stack_buf[STACK_CAPACITY * sizeof(uint64_t)];
    std::pmr::monotonic_buffer_resource pool{stack_buf, sizeof(stack_buf)};
    std::pmr::polymorphic_allocator<uint64_t> alloc{&pool};

    // Allocate and load values. The actual mod_size may be smaller than declared
    // if the modulus has leading zero bytes.
    const auto base = load({alloc.allocate(declared_base_size), declared_base_size}, base_bytes);
    const auto [mod_odd, mod_tz, mod_size] =
        load_mod({alloc.allocate(declared_mod_size), declared_mod_size}, mod_bytes);
    INTX_REQUIRE(!mod_odd.empty());  // Modulus of zero must be handled outside.
    // Result sized to actual mod value, not declared byte length. store() zero-fills leading bytes.
    const auto result = std::span{alloc.allocate(mod_size), mod_size};
    std::ranges::fill(result, uint64_t{0});

    if (exp.empty())  // Exponent is 0:
    {
        // Result is 1 except when mod is 1.
        if (mod_tz != 0 || mod_odd.size() != 1 || mod_odd[0] != 1)  // mod != 1
            result[0] = 1;
    }
    else if (base.empty())  // base is 0: 0^exp = 0 for exp > 0.
    {
    }
    else
    {
        // The main part is approached by following the procedure for the most general case of an
        // even modulus, conditionally skipping trivial sub-parts.
        // See "Montgomery reduction with even modulus" by Çetin Kaya Koç.
        // https://cetinkayakoc.net/docs/j34.pdf

        // The "odd" part is trivial if the modulus is a pure power of two.
        const auto odd_is_trivial = mod_odd.size() == 1 && mod_odd[0] == 1;

        // The "power-of-two" part is trivial if the modulus is odd.
        const auto pow2_is_trivial = mod_tz == 0;

        const auto odd_size = mod_odd.size();
        const size_t pow2_size = (mod_tz + 63) / 64;

        // Combining results via CRT is needed when both parts are non-trivial.
        const auto need_crt = !pow2_is_trivial && !odd_is_trivial;

        // Allocate operation scratch (dead after each call, reused sequentially).
        const size_t odd_scratch =
            !odd_is_trivial ? (MAX_PRECOMPUTED + 3) * odd_size + 3 * base.size() + 2 : 0;
        const size_t pow2_scratch = !pow2_is_trivial ? pow2_size : 0;
        const size_t inv_scratch = need_crt ? 2 * pow2_size : 0;
        const size_t op_scratch_size = std::max({odd_scratch, pow2_scratch, inv_scratch});
        const auto op_scratch = std::span{alloc.allocate(op_scratch_size), op_scratch_size};

        // Place the odd result directly in the result buffer if the CRT is not needed.
        const auto result_odd =
            need_crt ? std::span{alloc.allocate(odd_size), odd_size} : result.first(odd_size);
        // Always place the power-of-two result in the result buffer.
        const auto result_pow2 = result.first(pow2_size);

        if (!odd_is_trivial) [[likely]]
            modexp_odd(result_odd, base, exp, mod_odd, op_scratch);

        if (!pow2_is_trivial)
            modexp_pow2(result_pow2, base, exp, mod_tz, op_scratch);

        if (need_crt)
        {
            const auto mod_odd_inv = std::span{alloc.allocate(pow2_size), pow2_size};
            const auto y = std::span{alloc.allocate(pow2_size), pow2_size};

            modinv_pow2(mod_odd_inv, mod_odd, op_scratch);
            sub(result_pow2, result_odd.first(std::min(odd_size, pow2_size)));
            mul(y, result_pow2, mod_odd_inv);
            mask_pow2(y, mod_tz);
            mul(result, mod_odd, y);
            add(result, result_odd);
        }
    }

    store(std::span{output, mod_bytes.size()}, result);
}
}  // namespace evmone::crypto
