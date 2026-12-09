// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2023 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "ecc_reference.hpp"
#include <evmone_precompiles/secp256k1.hpp>
#include <gtest/gtest.h>
#include <test/utils/utils.hpp>

using namespace evmone::crypto::secp256k1;
using namespace evmc::literals;
using namespace evmone::test;

namespace
{
/// Scalar multiplication in secp256k1.
///
/// Computes [c]P for a point in affine coordinate on the secp256k1 curve.
/// Convenience wrapper for point multiplication test.
AffinePoint mul(const AffinePoint& p, const uint256& c) noexcept
{
    const auto r = evmone::crypto::ecc::mul(p, c);
    return evmone::crypto::ecc::to_affine<Curve>(r);
}
}  // namespace

TEST(secp256k1, scalar_inv)
{
    const evmone::crypto::ModArith n{Curve::ORDER};

    for (const auto& t : {
             1_u256,
             0x6e140df17432311190232a91a38daed3ee9ed7f038645dd0278da7ca6e497de_u256,
             Curve::ORDER - 1,
         })
    {
        ASSERT_LT(t, Curve::ORDER);
        const auto a = n.to_internal(t);
        const auto a_inv = n.inv(a);
        const auto p = n.mul(a, a_inv);
        EXPECT_EQ(n.from_internal(p), 1) << hex(t);
    }
}

TEST(secp256k1, point_to_address)
{
    // Check if converting the point at infinity gives the known address.
    // https://www.google.com/search?q=0x3f17f1962B36e491b30A40b2405849e597Ba5FB5
    // https://etherscan.io/address/0x3f17f1962b36e491b30a40b2405849e597ba5fb5
    EXPECT_EQ(to_address({}), 0x3f17f1962B36e491b30A40b2405849e597Ba5FB5_address);
}

TEST(crypto, secp256k1_hash_to_number)
{
    const auto max_h = ~uint256{};
    const auto hm = max_h % Curve::FIELD_PRIME;

    // Optimized mod.
    const auto hm2 = max_h - Curve::FIELD_PRIME;
    EXPECT_EQ(hm2, hm);
}

TEST(crypto, secp256k1_pt_add_same_y)
{
    // G and the point (βx, y), with β a cube root of unity, have the same y coordinate.
    namespace ecc = evmone::crypto::ecc;
    const auto& p = G;
    const AffinePoint q{0xbcace2e99da01887ab0102b696902325872844067f15e98da7bba04400b88fcb_u256,
        0x483ada7726a3c4655da4fbfc0e1108a8fd17b448a68554199c47d08ffb10d4b8_u256};
    const AffinePoint e{0xc994b69768832bcbff5e9ab39ae8d1d3763bbf1e531bed98fe51de5ee84f50fb_u256,
        0xb7c52588d95c3b9aa25b0403f1eef75702e84bb7597aabe663b82f6f04ef2777_u256};
    const Curve::Fp z{2};
    const auto zz = sqr(z);
    const ecc::JacobianPoint<Curve> jq{q.x * zz, q.y * zz * z, z};
    EXPECT_EQ(ecc::to_affine(ecc::add(ecc::JacobianPoint<Curve>{p}, jq)), e);
}

TEST(crypto, secp256k1_pt_mul_inf)
{
    const AffinePoint p1{0x18f4057699e2d9679421de8f4e11d7df9fa4b9e7cb841ea48aed75f1567b9731_u256,
        0x6db5b7ecd8e226c06f538d15173267bf1e78acc02bb856e83b3d6daec6a68144_u256};
    const AffinePoint inf;

    EXPECT_EQ(mul(p1, 0), inf);
    EXPECT_EQ(mul(p1, Curve::ORDER), inf);
    EXPECT_EQ(mul(inf, 0), inf);
    EXPECT_EQ(mul(inf, 1), inf);
    EXPECT_EQ(mul(inf, Curve::ORDER - 1), inf);
    EXPECT_EQ(mul(inf, Curve::ORDER), inf);
}

TEST(crypto, secp256k1_pt_mul)
{
    const AffinePoint p1{0x18f4057699e2d9679421de8f4e11d7df9fa4b9e7cb841ea48aed75f1567b9731_u256,
        0x6db5b7ecd8e226c06f538d15173267bf1e78acc02bb856e83b3d6daec6a68144_u256};

    {
        const auto d{100000000000000000000_u256};
        const AffinePoint e{0x4c34e6dc48badd579d1ce4702fd490fb98fa0e666417bfc2d4ff8e957d99c565_u256,
            0xb53da5be179d80c7f07226ba79b6bce643d89496b37d6bc2d111b009e37cc28b_u256};
        const auto r = mul(p1, d);
        EXPECT_EQ(r, e);
    }

    {
        const auto d{100000000000000000000000000000000_u256};
        const AffinePoint e{0xf86902594c8a4e4fc5f6dfb27886784271302c6bab3dc4350a0fe7c5b056af66_u256,
            0xb5748aa8f9122bfdcbf5846f6f8ec76f41626642a3f2ea0f483c92bf915847ad_u256};
        const auto r = mul(p1, d);
        EXPECT_EQ(r, e);
    }

    {
        const auto u1 = 0xd17a4c1f283fa5d67656ea81367b520eaa689207e5665620d4f51c7cf85fa220_u256;
        const AffinePoint e{0x39cb41b2567f68137aae52e99dbe91cd38d9faa3ba6be536a04355b63a7964fe_u256,
            0xf31e6abd08cbd8e4896c9e0304b25000edcd52a9f6d2bac7cfbdad2c835c9a35_u256};
        const auto r = mul(G, u1);
        EXPECT_EQ(r, e);
    }
}

namespace
{
struct TestCase
{
    std::string_view input;
    std::string_view expected_output;
};

const TestCase TEST_CASES[]{
    // clang-format off
    //
    {"18c547e4f7b0f325ad1e56f57e26c745b09a3e503d86e00e5255ff7f715d3d1c 000000000000000000000000000000000000000000000000000000000000001c 73b1693892219d736caba55bdb67216e485557ea6b6af75f37096c9aa6a5a75f eeb940b1d03b21e36b0e47e79769f095fe2ab855bd91e3a38756b7d75a9c4549",
        "000000000000000000000000a94f5374fce5edbc8e2a8697c15331677e6ebf0b"},
    //
    {"18c547e4f7b0f325ad1e56f57e26c745b09a3e503d86e00e5255ff7f715d3d1c 000000000000000000000000000000000000000000000000000000000000001b 7af9e73057870458f03c143483bc5fcb6f39d01c9b26d28ed9f3fe23714f6628 3134a4ba8fafe11b351a720538398a5635e235c0b3258dce19942000731079ec",
        "0000000000000000000000009a04aede774152f135315670f562c19c5726df2c"},
    // z == Order
    {"fffffffffffffffffffffffffffffffebaaedce6af48a03bbfd25e8cd0364141 000000000000000000000000000000000000000000000000000000000000001b 7af9e73057870458f03c143483bc5fcb6f39d01c9b26d28ed9f3fe23714f6628 3134a4ba8fafe11b351a720538398a5635e235c0b3258dce19942000731079ec",
        "000000000000000000000000b32cf3c8616537a28583fc00d29a3e8c9614cd61"},
    //
    {"6b8d2c81b11b2d699528dde488dbdf2f94293d0d33c32e347f255fa4a6c1f0a9 000000000000000000000000000000000000000000000000000000000000001b 79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798 6b8d2c81b11b2d699528dde488dbdf2f94293d0d33c32e347f255fa4a6c1f0a9",
        {}},
    // r == 0
    {"18c547e4f7b0f325ad1e56f57e26c745b09a3e503d86e00e5255ff7f715d3d1c 000000000000000000000000000000000000000000000000000000000000001c 0000000000000000000000000000000000000000000000000000000000000000 eeb940b1d03b21e36b0e47e79769f095fe2ab855bd91e3a38756b7d75a9c4549",
        {}},
    // s == 0
    {"18c547e4f7b0f325ad1e56f57e26c745b09a3e503d86e00e5255ff7f715d3d1c 000000000000000000000000000000000000000000000000000000000000001c 73b1693892219d736caba55bdb67216e485557ea6b6af75f37096c9aa6a5a75f 0000000000000000000000000000000000000000000000000000000000000000",
        {}},
    // r >= Order
    {"18c547e4f7b0f325ad1e56f57e26c745b09a3e503d86e00e5255ff7f715d3d1c 000000000000000000000000000000000000000000000000000000000000001c fffffffffffffffffffffffffffffffebaaedce6af48a03bbfd25e8cd0364141 eeb940b1d03b21e36b0e47e79769f095fe2ab855bd91e3a38756b7d75a9c4549",
        {}},
    // s >= Order
    {"18c547e4f7b0f325ad1e56f57e26c745b09a3e503d86e00e5255ff7f715d3d1c 000000000000000000000000000000000000000000000000000000000000001c 73b1693892219d736caba55bdb67216e485557ea6b6af75f37096c9aa6a5a75f fffffffffffffffffffffffffffffffebaaedce6af48a03bbfd25e8cd0364141",
        {}},
    // r is in range but is not the x coordinate of any curve point: 5**3 + 7 is not a quadratic
    // residue modulo the field prime, so no point has x == 5.
    {"18c547e4f7b0f325ad1e56f57e26c745b09a3e503d86e00e5255ff7f715d3d1c 000000000000000000000000000000000000000000000000000000000000001c 0000000000000000000000000000000000000000000000000000000000000005 3134a4ba8fafe11b351a720538398a5635e235c0b3258dce19942000731079ec",
        {}},
    // u1 == u2 && R == G
    {"c5d2460186f7233c927e7db2dcc703c0e500b653ca82273b7bfad8045d85a470 000000000000000000000000000000000000000000000000000000000000001b 79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798 3a2db9fe7908dcc36d81824d2338fc3dd5ae2692e4c6790043d7868872b09cd1",
        "0000000000000000000000002e4db28b1f03ec8acfc2865e0c08308730e7ddf2"},
    // u1 == -u2 && R == -G
    {"c5d2460186f7233c927e7db2dcc703c0e500b653ca82273b7bfad8045d85a470 000000000000000000000000000000000000000000000000000000000000001c 79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798 c5d2460186f7233c927e7db2dcc703c0e500b653ca82273b7bfad8045d85a470",
        "0000000000000000000000002e4db28b1f03ec8acfc2865e0c08308730e7ddf2"},
    // 13u1 == u2 && R == -13G
    {"c5d2460186f7233c927e7db2dcc703c0e500b653ca82273b7bfad8045d85a470 000000000000000000000000000000000000000000000000000000000000001b f28773c2d975288bc7d1d205c3748651b075fbc6610e58cddeeddf8f19405aa8 533e9827446324ac92450a05ef04622bc0081f8d5b394e4d7b514ed35c946ee9",
        {}},
    // 13u1 == u2 && R == 13G
    {"c5d2460186f7233c927e7db2dcc703c0e500b653ca82273b7bfad8045d85a470 000000000000000000000000000000000000000000000000000000000000001c f28773c2d975288bc7d1d205c3748651b075fbc6610e58cddeeddf8f19405aa8 533e9827446324ac92450a05ef04622bc0081f8d5b394e4d7b514ed35c946ee9",
        "000000000000000000000000fc4b7e97f115ac81f9a6997254892b45e8159d46"},
    // R == 2G, low s
    {"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff 000000000000000000000000000000000000000000000000000000000000001c c6047f9441ed7d6d3045406e95c07cd85c778e4b8cef3ca7abac09b95c709ee5 000000000000000000000000000000000000000000000000000000000000000b",
        "000000000000000000000000a77cc0129dba3df2c0e27f2bfe79a18b498f8934"},
    // R == 2G, high s
    {"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff 000000000000000000000000000000000000000000000000000000000000001c c6047f9441ed7d6d3045406e95c07cd85c778e4b8cef3ca7abac09b95c709ee5 fffffffffffffffffffffffffffffffebaaedce6af48a03bbfd25e8cd036413b",
        "000000000000000000000000bbb10a3b5835400b63ca00372c16db781220fb0b"},
    // R == 2G, s == ORDER/2: the highest s a strict (EIP-2) recovery accepts.
    {"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff 000000000000000000000000000000000000000000000000000000000000001c c6047f9441ed7d6d3045406e95c07cd85c778e4b8cef3ca7abac09b95c709ee5 7fffffffffffffffffffffffffffffff5d576e7357a4501ddfe92f46681b20a0",
        "00000000000000000000000090dd1d3d5a9814647c17016ce932360f61639baa"},
    // R == 2G, s == ORDER/2 + 1: the lowest s a strict recovery rejects.
    {"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff 000000000000000000000000000000000000000000000000000000000000001c c6047f9441ed7d6d3045406e95c07cd85c778e4b8cef3ca7abac09b95c709ee5 7fffffffffffffffffffffffffffffff5d576e7357a4501ddfe92f46681b20a1",
        "00000000000000000000000026944cf58be26228fdf1e153c37e2152a21a7a97"},
    // R == 3G, low s
    {"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff 000000000000000000000000000000000000000000000000000000000000001c f9308a019258c31049344f85f89d5229b531c845836f99b08601f113bce036f9 0000000000000000000000000000000000000000000000000000000000000010",
        "000000000000000000000000620833dce54ca9329f13a22c3831b102f15df27c"},
    // R == 3G, high s
    {"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff 000000000000000000000000000000000000000000000000000000000000001c f9308a019258c31049344f85f89d5229b531c845836f99b08601f113bce036f9 fffffffffffffffffffffffffffffffebaaedce6af48a03bbfd25e8cd036412a",
        "000000000000000000000000b0e0b5974d71cd6d9142451cc94291dec4191b8b"},
    // R == 4G, low s
    {"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff 000000000000000000000000000000000000000000000000000000000000001c e493dbf1c10d80f3581e4904930b1404cc6c13900ee0758474fa94abe8c4cd13 0000000000000000000000000000000000000000000000000000000000000020",
        "0000000000000000000000009d39e4bd10915d73b7d6ba205c1aefd814710aaa"},
    // R == 4G, high s
    {"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff 000000000000000000000000000000000000000000000000000000000000001c e493dbf1c10d80f3581e4904930b1404cc6c13900ee0758474fa94abe8c4cd13 fffffffffffffffffffffffffffffffebaaedce6af48a03bbfd25e8cd0364112",
        "0000000000000000000000000a6fe081a013109d981bad2c5143d7a1fd3bfef7"},
    // r is 2²¹¹ in Montgomery form, so its inversion starts with 211 halvings.
    {"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff 000000000000000000000000000000000000000000000000000000000000001b fb32ac4589f7fffffffffffffffffffec0c90dd2712366d95e41bae1c6695cd1 0000000000000000000000000000000000000000000000000000000000000010",
        "000000000000000000000000346a60e71a13a55112bfe50c5856eea1dd2c51cf"},
    // r in Montgomery form needs 617 safegcd divsteps to invert, the most we found for the order.
    {"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff 000000000000000000000000000000000000000000000000000000000000001b d3d9294a954cfd41b726502358696885cae9411ec23f9d8899322fb326c1fffe 0000000000000000000000000000000000000000000000000000000000000010",
        "0000000000000000000000003e64272a5c27e766171a9230424eaa4f4aa35c69"},
    // clang-format on
};
}  // namespace

TEST(crypto, ecrecovery_malleable)
{
    for (const auto& [input_hex, expected_output_hex] : TEST_CASES)
    {
        const auto input = from_spaced_hex(input_hex).value();
        ASSERT_EQ(input.size(), 128);

        const std::span<const uint8_t, 128> input_span{input};
        const auto hash = input_span.subspan<0, 32>();
        const auto v_bytes = input_span.subspan<32, 32>();
        const auto r_bytes = input_span.subspan<64, 32>();
        const auto s_bytes = input_span.subspan<96, 32>();

        const auto v = be::unsafe::load<uint256>(v_bytes.data());
        ASSERT_TRUE(v == 27 || v == 28);
        const bool parity = v == 28;

        const auto result = ecrecover(hash, r_bytes, s_bytes, parity);

        if (expected_output_hex.empty())
        {
            EXPECT_FALSE(result.has_value());
        }
        else
        {
            ASSERT_TRUE(result.has_value());
            EXPECT_EQ(std::string(24, '0') + hex(*result), expected_output_hex);
        }
    }
}

TEST(crypto, ecrecovery_strict)
{
    const auto order_half = "7fffffffffffffffffffffffffffffff5d576e7357a4501ddfe92f46681b20a0"_hex;
    ASSERT_EQ(order_half.size(), 32);

    for (const auto& [input_hex, malleable_expected_output_hex] : TEST_CASES)
    {
        const auto input = from_spaced_hex(input_hex).value();
        ASSERT_EQ(input.size(), 128);

        const std::span<const uint8_t, 128> input_span{input};
        const auto hash = input_span.subspan<0, 32>();
        const auto v_bytes = input_span.subspan<32, 32>();
        const auto r_bytes = input_span.subspan<64, 32>();
        const auto s_bytes = input_span.subspan<96, 32>();

        // Both are 32-byte big-endian values, so the byte-wise order is the numeric one.
        const auto s_high = std::ranges::lexicographical_compare(order_half, s_bytes);
        const auto expected_output_hex =
            !s_high ? malleable_expected_output_hex : std::string_view{};

        const auto v = be::unsafe::load<uint256>(v_bytes.data());
        ASSERT_TRUE(v == 27 || v == 28);
        const bool parity = v == 28;

        const auto result = ecrecover(hash, r_bytes, s_bytes, parity, RecoveryMode::strict);

        if (expected_output_hex.empty())
        {
            EXPECT_FALSE(result.has_value());
        }
        else
        {
            ASSERT_TRUE(result.has_value());
            EXPECT_EQ(std::string(24, '0') + hex(*result), expected_output_hex);
        }
    }
}
