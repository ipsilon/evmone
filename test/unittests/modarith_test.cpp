// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2023 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include <evmone_precompiles/modarith.hpp>
#include <evmone_precompiles/mul_mont_adx.hpp>
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <random>

using namespace intx;
using namespace evmone::crypto;

constexpr auto P23 = 23_u256;
constexpr auto BN254Mod = 0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd47_u256;
constexpr auto BN254_ORDER =
    0x30644e72e131a029b85045b68181585d2833e84879b9709143e1f593f0000001_u256;
constexpr auto Secp256k1Mod =
    0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffefffffc2f_u256;
constexpr auto SECP256K1_ORDER =
    0xfffffffffffffffffffffffffffffffebaaedce6af48a03bbfd25e8cd0364141_u256;
constexpr auto SECP256R1_MOD =
    0xffffffff00000001000000000000000000000000ffffffffffffffffffffffff_u256;
constexpr auto SECP256R1_ORDER =
    0xffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551_u256;
constexpr auto M256 = 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff_u256;
constexpr auto BLS12384Mod =
    0x1a0111ea397fe69a4b1ba7b6434bacd764774b84f38512bf6730d2a0f6b0f6241eabfffeb153ffffb9feffffffffaaab_u384;


namespace
{
template <typename UintT, const UintT& Mod>
struct ModA : ModArith<UintT>
{
    using uint = UintT;
    ModA() : ModArith<UintT>{Mod} {}

#ifdef __x86_64__
    static constexpr bool P256 = static_cast<const void*>(&Mod) == &SECP256R1_MOD;
#else
    static constexpr bool P256 = false;
#endif

    /// Whether x is in the range of the internal values: any value for the P-256 kernels.
    static bool is_internal(const UintT& x) noexcept { return P256 || x < Mod; }

    /// Returns a value of the internal range other than x congruent to x, if there is one.
    static UintT other_internal(const UintT& x) noexcept { return P256 && x < ~Mod ? x + Mod : x; }
};

#ifdef __x86_64__
template <const uint256& Mod>
struct ModAdx : ModArithAdx<Mod>
{
    using uint = uint256;
    static constexpr bool NEEDS_ADX = true;
    static constexpr bool LAZY = Mod[3] < (uint64_t{1} << 62);
    static constexpr bool P256 = &Mod == &SECP256R1_MOD;

    ModAdx() : ModArithAdx<Mod>{Mod} {}

    /// Whether x is in the range of the internal values: below 2⋅Mod for the lazy fields and any
    /// value for P-256.
    static bool is_internal(const uint256& x) noexcept
    {
        return LAZY ? x < 2 * Mod : (P256 || x < Mod);
    }

    /// Returns a value of the internal range other than x congruent to x, if there is one.
    static uint256 other_internal(const uint256& x) noexcept
    {
        if (x >= Mod)
            return x - Mod;
        return LAZY || (P256 && x < ~Mod) ? x + Mod : x;
    }
};
#endif

template <typename Mod>
class modarith_test : public testing::Test
{
protected:
    void SetUp() override
    {
#ifdef __x86_64__
        if (requires { Mod::NEEDS_ADX; } && !cpu_has_adx)
            GTEST_SKIP() << "no BMI2 and ADX instructions";
#endif
    }
};

template <typename Mod>
auto get_test_values(const Mod& m) noexcept
{
    using Uint = Mod::uint;
    return std::array{
        m.mod() - 1,
        m.mod() - 2,
        m.mod() / 2 + 1,
        m.mod() / 2,
        m.mod() / 2 - 1,
        Uint{2},
        Uint{1},
        Uint{0},
    };
}

[[maybe_unused]] void constexpr_test()
{
    // Make sure ModArith works in constexpr.
    static constexpr ModArith m{BN254Mod};
    static_assert(m.mod() == BN254Mod);

    static constexpr auto a = m.to_internal(3);
    static constexpr auto b = m.to_internal(11);
    static_assert(m.add(a, b) == m.to_internal(14));
    static_assert(m.sub(a, b) == m.to_internal(BN254Mod - 8));
    static_assert(m.mul(a, b) == m.to_internal(33));
    static_assert(m.mul(m.inv(a), a) == m.to_internal(1));
    static_assert(m.inv(0) == 0);
}

template <typename Mod>
bool is_invertible(const typename Mod::uint& x) noexcept
{
    // The prime factors of M256 = 2²⁵⁶ - 1, the only modulus here with non-invertible values > 0.
    static constexpr std::array M256_FACTORS{3_u256, 5_u256, 17_u256, 257_u256, 641_u256,
        65537_u256, 274177_u256, 6700417_u256, 67280421310721_u256, 59649589127497217_u256,
        5704689200685129054721_u256};

    if constexpr (std::is_same_v<Mod, ModA<uint256, M256>>)
        return std::ranges::none_of(M256_FACTORS, [&](auto p) { return x % p == 0; });
    else
        return x != 0;
}

/// Returns a pseudo-random value less than m.mod() with the word k % N saturated:
/// such values hit more carry edge cases.
template <typename Mod>
auto random_value(const Mod& m, std::mt19937_64& rng, size_t k) noexcept
{
    using Uint = Mod::uint;
    Uint v;
    for (size_t i = 0; i < Uint::num_words; ++i)
        v[i] = rng();
    v[k % Uint::num_words] = ~uint64_t{0};
    return v % m.mod();
}

}  // namespace

using test_types =
    testing::Types<ModA<uint256, P23>, ModA<uint256, BN254Mod>, ModA<uint256, BN254_ORDER>,
        ModA<uint256, Secp256k1Mod>, ModA<uint256, SECP256K1_ORDER>, ModA<uint256, SECP256R1_MOD>,
        ModA<uint256, SECP256R1_ORDER>, ModA<uint256, M256>, ModA<uint384, BLS12384Mod>
#ifdef __x86_64__
        ,
        ModAdx<BN254Mod>, ModAdx<Secp256k1Mod>, ModAdx<SECP256R1_MOD>
#endif
        >;
TYPED_TEST_SUITE(modarith_test, test_types);

TYPED_TEST(modarith_test, to_from_internal)
{
    const typename TypeParam::uint v = 1;

    const TypeParam s;
    const auto x = s.to_internal(v);
    EXPECT_EQ(s.from_internal(x), v);
}

TYPED_TEST(modarith_test, to_from_internal_0)
{
    const TypeParam s;
    EXPECT_EQ(s.to_internal(0), 0);
    EXPECT_EQ(s.from_internal(0), 0);
}

TYPED_TEST(modarith_test, to_from_internal_edges)
{
    // The conversions of the values around mod and of the ends of the internal range.
    using Uint = TypeParam::uint;
    const TypeParam m;
    for (const auto& x : {m.mod() - 1, m.mod(), m.mod() + 1, ~Uint{0}})
    {
        const auto xi = m.to_internal(x);
        EXPECT_TRUE(TypeParam::is_internal(xi)) << hex(x);
        EXPECT_EQ(m.from_internal(xi), x % m.mod()) << hex(x);
    }
    for (const auto& x : {Uint{0}, m.mod() - 1})
        EXPECT_EQ(m.from_internal(TypeParam::other_internal(x)), m.from_internal(x)) << hex(x);
}

TEST(modarith, to_from_internal_large)
{
    // Values above 2²⁵⁶ − mod, which the kernel for mod < 2²⁵⁵ does not take as its first factor.
    const ModArith m{BN254Mod};
    for (const auto& x : {0xf23b027a9731904aff46bdd07d613c189994b995d38b52a650dfacd569e808fd_u256,
             0xecdeebbd734f5bfdb84c9861232dba0181b12b3c8c6298247e0043b5d16917e5_u256,
             0xe9c090b7b4d7476c4e114417c55b59a859f62df27ea0f4860fb658e175983c81_u256})
        EXPECT_EQ(m.from_internal(m.to_internal(x)), x % BN254Mod);
}

TYPED_TEST(modarith_test, add)
{
    const TypeParam m;
    const auto values = get_test_values(m);

    for (const auto& x : values)
    {
        const auto xm = m.to_internal(x);
        for (const auto& y : values)
        {
            const auto expected =
                udivrem(intx::uint<TypeParam::uint::num_bits + 64>{x} + y, m.mod()).rem;

            const auto ym = m.to_internal(y);
            const auto s1m = m.add(xm, ym);
            const auto s1 = m.from_internal(s1m);
            EXPECT_EQ(s1, expected);

            // Conversion to Montgomery form is not necessary for addition to work.
            const auto s2 = m.reduce(m.add(x, y));
            EXPECT_EQ(s2, expected);
        }
    }
}

TYPED_TEST(modarith_test, sub)
{
    const TypeParam m;
    const auto values = get_test_values(m);

    for (const auto& x : values)
    {
        const auto xm = m.to_internal(x);
        for (const auto& y : values)
        {
            const auto expected =
                udivrem(intx::uint<TypeParam::uint::num_bits + 64>{x} + m.mod() - y, m.mod()).rem;

            const auto ym = m.to_internal(y);
            const auto d1m = m.sub(xm, ym);
            const auto d1 = m.from_internal(d1m);
            EXPECT_EQ(d1, expected);

            // Conversion to Montgomery form is not necessary for subtraction to work.
            const auto d2 = m.reduce(m.sub(x, y));
            EXPECT_EQ(d2, expected);
        }
    }
}

TYPED_TEST(modarith_test, mul)
{
    const TypeParam m;
    const auto values = get_test_values(m);

    for (const auto& x : values)
    {
        const auto xm = m.to_internal(x);
        for (const auto& y : values)
        {
            const auto expected = udivrem(umul(x, y), m.mod()).rem;

            const auto ym = m.to_internal(y);
            const auto pm = m.mul(xm, ym);
            const auto p = m.from_internal(pm);
            EXPECT_EQ(p, expected);
        }
    }
}

TYPED_TEST(modarith_test, mul_random)
{
    using Uint = TypeParam::uint;
    const TypeParam m;
    std::mt19937_64 rng{1};  // NOLINT(cert-msc51-cpp)
    for (size_t i = 0; i < 1000; ++i)
    {
        const auto x = random_value(m, rng, i);
        const auto y = random_value(m, rng, i / Uint::num_words);
        const auto pm = m.mul(m.to_internal(x), m.to_internal(y));
        EXPECT_TRUE(TypeParam::is_internal(pm));
        EXPECT_EQ(m.from_internal(pm), udivrem(umul(x, y), m.mod()).rem);
        // On x86-64 ModArith<uint256>::mul() has the BMI2 and ADX kernels.
        EXPECT_EQ(m.reduce(pm), mul_mont_generic(m.to_internal(x), m.to_internal(y), m.mod(),
                                    compute_mont_mod_inv(m.mod())));
    }
}

TYPED_TEST(modarith_test, sqr_random)
{
    using Uint = TypeParam::uint;
    const TypeParam m;
    std::mt19937_64 rng{3};  // NOLINT(cert-msc51-cpp)
    std::vector<Uint> xs{0, 1, 2, m.mod() - 1, m.mod() - 2, m.mod() / 2, m.mod() / 2 + 1};
    for (size_t i = 0; i < 2000; ++i)
        xs.push_back(random_value(m, rng, i));
    // x is a copy: with x in the vector, GCC 16 at -O1 finds no registers for sqr(x).
    for (const auto x : xs)
    {
        const auto xi = m.to_internal(x);
        const auto sq = m.sqr(xi);
        EXPECT_TRUE(TypeParam::is_internal(sq));
        EXPECT_EQ(m.reduce(sq), m.reduce(m.mul(xi, xi))) << hex(x);
        // The internal forms of x < mod cover [0, mod) too: square them directly.
        const auto sx = m.sqr(x);
        EXPECT_EQ(m.reduce(sx), mul_mont_generic(x, x, m.mod(), compute_mont_mod_inv(m.mod())))
            << hex(x);
    }
}

TYPED_TEST(modarith_test, other_internal_values)
{
    // The operations take any value of the internal range: replace the inputs with other
    // values congruent to them, where the internal range has them.
    const TypeParam m;
    std::mt19937_64 rng{4};  // NOLINT(cert-msc51-cpp)
    auto values = get_test_values(m);
    for (size_t i = 0; i < 100; ++i)
    {
        const auto x = m.to_internal(random_value(m, rng, i));
        const auto y = m.to_internal(random_value(m, rng, i + 1));
        const auto xo = TypeParam::other_internal(x);
        const auto yo = TypeParam::other_internal(y);
        ASSERT_TRUE(TypeParam::is_internal(xo));
        ASSERT_EQ(m.reduce(xo), m.reduce(x));
        EXPECT_EQ(m.from_internal(xo), m.from_internal(x));
        EXPECT_EQ(m.reduce(m.add(xo, yo)), m.reduce(m.add(x, y)));
        EXPECT_EQ(m.reduce(m.sub(xo, yo)), m.reduce(m.sub(x, y)));
        EXPECT_EQ(m.reduce(m.sub(xo, y)), m.reduce(m.sub(x, yo)));
        EXPECT_EQ(m.reduce(m.mul(xo, yo)), m.reduce(m.mul(x, y)));
        EXPECT_EQ(m.reduce(m.sqr(xo)), m.reduce(m.sqr(x)));
        EXPECT_EQ(m.inv(xo), m.inv(x));
    }
    for (const auto& v : values)
    {
        const auto x = m.to_internal(v);
        const auto xo = TypeParam::other_internal(x);
        EXPECT_EQ(m.reduce(m.mul(xo, xo)), m.reduce(m.mul(x, x)));
        EXPECT_EQ(m.reduce(m.sqr(xo)), m.reduce(m.sqr(x)));
    }
}

TYPED_TEST(modarith_test, inv_random)
{
    using Uint = TypeParam::uint;
    const TypeParam m;
    std::mt19937_64 rng{2};  // NOLINT(bugprone-random-generator-seed)
    for (size_t i = 0; i < 1000; ++i)
    {
        Uint x;
        for (size_t j = 0; j < Uint::num_words; ++j)
            x[j] = rng();
        x %= m.mod();

        const auto xm_inv = m.inv(m.to_internal(x));
        if (!is_invertible<TypeParam>(x))
        {
            EXPECT_EQ(xm_inv, 0);
            continue;
        }
        EXPECT_LT(xm_inv, m.mod());
        EXPECT_EQ(m.from_internal(m.mul(m.to_internal(x), xm_inv)), 1);
    }
}

TYPED_TEST(modarith_test, modinv_structured)
{
    // modinv_scaled() of small values and values near powers of 2, whose runs of equal bits drive
    // the inversion to its limits; ModArith::inv() only sees Montgomery forms, which look random.
    // The scales are 1 and both ends of [0, mod); ModArith::inv() uses R² % mod.
    // For M256, 2⁶⁴ + 1 is not invertible but its gcd with M256 is 1 modulo 2⁶⁴.
    using Uint = TypeParam::uint;
    const TypeParam m;
    const auto check = [&](const Uint& x) {
        if (x >= m.mod())
            return;
        for (const auto& scale : {Uint{1}, Uint{0}, m.mod() - 1})
        {
            const auto x_inv = modinv_scaled(x, scale, m.mod());
            if (!is_invertible<TypeParam>(x))
                EXPECT_EQ(x_inv, 0) << hex(x);
            else
            {
                EXPECT_LT(x_inv, m.mod()) << hex(x);
                EXPECT_EQ(udivrem(umul(x, x_inv), m.mod()).rem, scale) << hex(x);
            }
        }
    };
    for (uint64_t j = 1; j < 1024; ++j)
        check(j);
    for (unsigned k = 10; k < Uint::num_bits; ++k)
    {
        const auto p = Uint{1} << k;
        for (uint64_t j = 0; j <= 8; ++j)
        {
            check(p + j);
            check(p - j);
        }
        check(m.mod() - p);
    }
}

TEST(modarith, modinv_many_divsteps)
{
    // The inputs needing the most divsteps of the safegcd algorithm that we found: 709 for 256 bits
    // and 1067 for 384 bits, while Theorem 11.2 of https://eprint.iacr.org/2019/266 bounds them by
    // 741 and 1110. They were found by running the divsteps backward from g = 0 and keeping the
    // predecessors of the smallest size.
    const auto check = []<typename Uint>(const Uint& x, const Uint& mod) {
        const auto x_inv = modinv_scaled(x, Uint{1}, mod);
        EXPECT_EQ(udivrem(umul(x, x_inv), mod).rem, 1);
    };
    check(0x8a285e7c34402ccfc61f06a750c782d02032bab6f5a035cfd32248aee0899657_u256,
        0x8c803e00ceb35ee2d2a74fa327c0799e1e16d40a072e10927a150123cd8d960d_u256);
    check(
        0xf0a6aa2ed2127c4fa6b7d42cf4a66f519e29f4e58476c245180fe73d2108d47311b621c48ec72f107fc121695ce9d2c5_u384,
        0xf85014810a9c3783b5da18cffc8c36bc78775b936c60a58c16f1f9ab7c19e735350b95889f789190c00a3579cebd35f9_u384);
}

TYPED_TEST(modarith_test, inv)
{
    const TypeParam m;
    for (const auto& x : get_test_values(m))
    {
        const auto xm = m.to_internal(x);
        const auto xm_inv = m.inv(xm);
        if (!is_invertible<TypeParam>(x))
        {
            EXPECT_EQ(xm_inv, 0);
            continue;
        }
        const auto pm = m.mul(xm, xm_inv);
        EXPECT_EQ(m.from_internal(pm), 1);
    }
}

TEST(modarith, modmuladd9)
{
    // The lazy variant takes and gives the values below 2⋅mod. The modulus 2²⁵⁵ - 19 is close to
    // a power of 2, so 9x + y needs the extra bit of the lazy quotient estimate.
    std::mt19937_64 rng{7};  // NOLINT(cert-msc51-cpp)
    for (const auto& mod : {BN254Mod, (1_u256 << 255) - 19})
    {
        const auto mod2 = 2 * mod;
        std::vector<uint256> values{0, 1, mod - 1, mod, mod + 1, mod2 - 2, mod2 - 1};
        for (size_t i = 0; i < 8; ++i)
            values.push_back(uint256{rng(), rng(), rng(), rng()} % mod2);
        auto ys = values;
        ys.push_back(mod2);

        for (const auto& x : values)
        {
            for (const auto& y : ys)
            {
                const auto expected = udivrem(uint320{x} * 9 + y, mod).rem;
                const auto r = modmuladd9<true>(x, y, mod);
                EXPECT_LT(r, mod2);
                EXPECT_EQ(r % mod, expected);
                if (x < mod && y <= mod)
                {
                    EXPECT_EQ(modmuladd9(x, y, mod), expected);
                }
            }
        }
    }
}

#ifdef __x86_64__
TEST(modarith, p256_almost_reduced)
{
    // The internal values for the P-256 field prime are any values below 2²⁵⁶.
    const ModArith m{SECP256R1_MOD};
    const auto reduce = [](const uint256& x) { return x >= SECP256R1_MOD ? x - SECP256R1_MOD : x; };
    const uint256 values[]{0, 1, 2, SECP256R1_MOD - 1, SECP256R1_MOD, SECP256R1_MOD + 1,
        SECP256R1_MOD + ((M256 - SECP256R1_MOD) >> 1), M256 - 1, M256};
    const auto m_inv = compute_mont_mod_inv(SECP256R1_MOD);
    for (const auto& x : values)
    {
        EXPECT_EQ(m.reduce(x), reduce(x));
        EXPECT_EQ(m.from_internal(x), m.from_internal(reduce(x)));
        EXPECT_EQ(m.inv(x), m.inv(reduce(x)));
        for (const auto& y : values)
        {
            // M256 + M256 and 0 - M256 need a second correction.
            const auto xr = reduce(x);
            const auto yr = reduce(y);
            EXPECT_EQ(m.reduce(m.add(x, y)), udivrem(uint320{xr} + yr, SECP256R1_MOD).rem);
            EXPECT_EQ(m.reduce(m.sub(x, y)), xr >= yr ? xr - yr : xr + SECP256R1_MOD - yr);
            EXPECT_EQ(m.reduce(m.mul(x, y)), m.reduce(m.mul(xr, yr)));
            // The kernel of the CPUs without BMI2 and ADX.
            EXPECT_EQ(m.reduce(mul_mont_256_generic(x, y, SECP256R1_MOD, m_inv)),
                m.reduce(m.mul(xr, yr)));
        }
    }
}

TEST(modarith, p256_adx_almost_reduced)
{
    if (!cpu_has_adx)
        GTEST_SKIP() << "no BMI2 and ADX instructions";

    // The internal values of the P-256 field prime with ModArithAdx are any values below 2²⁵⁶.
    static constexpr ModArithAdx<SECP256R1_MOD> m{SECP256R1_MOD};
    const ModArith r{SECP256R1_MOD};
    const auto reduce = [](const uint256& x) { return x >= SECP256R1_MOD ? x - SECP256R1_MOD : x; };
    const uint256 values[]{0, 1, 2, SECP256R1_MOD - 1, SECP256R1_MOD, SECP256R1_MOD + 1,
        SECP256R1_MOD + ((M256 - SECP256R1_MOD) >> 1), M256 - 1, M256};
    for (const auto& x : values)
    {
        const auto xr = reduce(x);
        EXPECT_EQ(m.reduce(x), xr);
        EXPECT_EQ(m.from_internal(x), r.from_internal(xr));
        EXPECT_EQ(m.inv(x), r.inv(xr));
        EXPECT_EQ(m.reduce(m.sqr(x)), r.reduce(r.mul(xr, xr)));
        for (const auto& y : values)
        {
            // M256 + M256 and 0 - M256 need a second correction.
            const auto yr = reduce(y);
            EXPECT_EQ(m.reduce(m.add(x, y)), udivrem(uint320{xr} + yr, SECP256R1_MOD).rem);
            EXPECT_EQ(m.reduce(m.sub(x, y)), xr >= yr ? xr - yr : xr + SECP256R1_MOD - yr);
            EXPECT_EQ(m.reduce(m.mul(x, y)), r.reduce(r.mul(xr, yr)));
        }
    }
}

TEST(modarith, bn254_adx_mul_complex)
{
    if (!cpu_has_adx)
        GTEST_SKIP() << "no BMI2 and ADX instructions";

    // The internal values of the BN254 field prime with ModArithAdx are any values below 2M.
    static constexpr ModArithAdx<BN254Mod> m{BN254Mod};
    const ModA<uint256, BN254Mod> r;
    const auto M2 = 2 * BN254Mod;
    std::vector<uint256> values{0, 1, BN254Mod - 1, BN254Mod, BN254Mod + 1, M2 - 2, M2 - 1};
    std::mt19937_64 rng{5};  // NOLINT(cert-msc51-cpp)
    for (size_t i = 0; i < 5; ++i)
        values.push_back(random_value(r, rng, i) + (i % 2 == 0 ? BN254Mod : 0));

    for (const auto& x0 : values)
    {
        for (const auto& x1 : values)
        {
            for (const auto& y0 : values)
            {
                for (const auto& y1 : values)
                {
                    uint256 c0;
                    uint256 c1;
                    m.mul_complex(c0, c1, x0, x1, y0, y1);
                    EXPECT_LT(c0, M2);
                    EXPECT_LT(c1, M2);
                    const auto rx0 = x0 % BN254Mod;
                    const auto rx1 = x1 % BN254Mod;
                    const auto ry0 = y0 % BN254Mod;
                    const auto ry1 = y1 % BN254Mod;
                    EXPECT_EQ(c0 % BN254Mod, r.sub(r.mul(rx0, ry0), r.mul(rx1, ry1)));
                    EXPECT_EQ(c1 % BN254Mod, r.add(r.mul(rx0, ry1), r.mul(rx1, ry0)));
                }
            }
        }
    }
}
#endif
