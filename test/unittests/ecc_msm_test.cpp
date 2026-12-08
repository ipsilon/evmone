// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "ecc_reference.hpp"
#include <evmone_precompiles/secp256k1.hpp>
#include <evmone_precompiles/secp256r1.hpp>
#include <gtest/gtest.h>
#ifdef __x86_64__
#include <evmone_precompiles/mul_mont_adx.hpp>
#endif

using namespace evmone::crypto;
using namespace intx;

namespace
{
struct Secp256k1
{
    using Curve = secp256k1::Curve;
    static constexpr auto GX = secp256k1::G.x.value();
    static constexpr auto GY = secp256k1::G.y.value();
    /// The largest k of the points Q = ±kG.
    static constexpr uint64_t K_MAX = 40;
};

struct Secp256r1
{
    using Curve = secp256r1::Curve;
    static constexpr auto GX = secp256r1::G.x.value();
    static constexpr auto GY = secp256r1::G.y.value();
    static constexpr uint64_t K_MAX = 2 * 256 + 2;
};

#ifdef __x86_64__
/// The parameters P with the curve arithmetic of ModArithAdx.
template <typename P>
struct Adx : P
{
    using Curve = WithAdx<typename P::Curve>;
    static constexpr bool NEEDS_ADX = true;
};
#endif

template <typename P>
class ecc_msm : public testing::Test
{
protected:
    void SetUp() override
    {
#ifdef __x86_64__
        if (requires { P::NEEDS_ADX; } && !cpu_has_adx)
            GTEST_SKIP() << "no BMI2 and ADX instructions";
#endif
    }
};

using ecc_msm_types = testing::Types<Secp256k1, Secp256r1
#ifdef __x86_64__
    ,
    Adx<Secp256k1>, Adx<Secp256r1>
#endif
    >;
TYPED_TEST_SUITE(ecc_msm, ecc_msm_types);

TYPED_TEST(ecc_msm, odd_multiples_of_g)
{
    // Compares the multiplication with the odd multiples of G and the interleaved width-w NAFs,
    // with the GLV decomposition where the curve has the endomorphism, with the binary
    // Straus-Shamir one, including points Q = ±kG, and Q = ±λkG with the endomorphism, equal to
    // the multiples in the tables and scalars that cancel.
    using C = TypeParam::Curve;
    using Fp = C::Fp;
    static constexpr auto N = C::ORDER;
    static constexpr bool GLV = requires { C::LAMBDA; };
    const ecc::AffinePoint<C> G{Fp{TypeParam::GX}, Fp{TypeParam::GY}};
    const auto g_multiples = ecc::odd_multiples<C, 256>(G);

    const auto to_affine = [](const ecc::JacobianPoint<C>& p) { return ecc::to_affine(p); };
    for (uint64_t k = 1; k <= TypeParam::K_MAX; ++k)
    {
        for (const bool endo : {false, true})
        {
            uint256 m = k;  // NOLINT(misc-const-correctness): changed only with GLV.
            if constexpr (GLV)
                m = endo ? mulmod(C::LAMBDA, m, N) : m;
            else if (endo)
                continue;

            for (const bool neg : {false, true})
            {
                const auto Q = to_affine(ecc::mul(G, neg ? N - m : m));
                // NOLINTNEXTLINE(misc-const-correctness): extended only with GLV.
                std::vector<std::array<uint256, 2>> scalars{
                    {0, 1},
                    {1, 0},
                    {0, 0},
                    {1, 1},
                    {k, 1},
                    {N - m, 1},  // u + v⋅(±m) ≡ 0 for one sign: R at infinity.
                    {1, N - 1},
                    {N - 1, N - 1},
                    {N - 2 * k, 2},
                    {uint256{1} << 255, (uint256{1} << 255) - k},
                    {N - 1 - k, k},
                    {0x5555555555555555555555555555555555555555555555555555555555555555_u256,
                        0xaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa_u256 %
                            N},
                };
                if constexpr (GLV)
                {
                    scalars.push_back({C::LAMBDA, 1});
                    scalars.push_back({N - C::LAMBDA, k});
                }
                for (const auto& [u, v] : scalars)
                {
                    const auto expected = to_affine(ecc::msm(u, G, v, Q));
                    const auto actual = to_affine(ecc::msm(u, g_multiples, v, Q));
                    EXPECT_EQ(actual, expected) << k << (endo ? "λ" : "") << (neg ? "-" : "+")
                                                << " " << hex(u) << " " << hex(v);
                }
            }
        }
    }
}
}  // namespace
