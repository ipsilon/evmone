// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2024 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "evmone_precompiles/bn254.hpp"
#include <gtest/gtest.h>

using namespace evmone::crypto::bn254;
using namespace intx;


TEST(crypto, bn254_pairing)
{
    const auto P1 = AffinePoint{
        0x1c76476f4def4bb94541d57ebba1193381ffa7aa76ada664dd31c16024c43f59_u256,
        0x3034dd2920f673e204fee2811c678745fc819b55d3e9d294e45c9b03a76aef41_u256,
    };
    // -P1:
    const auto nP1 = -P1;
    // P1 * 17:
    const auto P1_17 = AffinePoint{
        0x22980b2e458ec77e258b19ca3a7b46181f63c6536307acae03eea236f6919eeb_u256,
        0x4eab993e2ba2cca2b08c216645e3fbcf80ae67515b2c49806c17b90c9d3cad3_u256,
    };

    const auto Q1 = ExtPoint{
        {
            0x04bf11ca01483bfa8b34b43561848d28905960114c8ac04049af4b6315a41678_u256,
            0x209dd15ebff5d46c4bd888e51a93cf99a7329636c63514396b4a452003a35bf7_u256,
        },
        {
            0x120a2a4cf30c1bf9845f20c6fe39e07ea2cce61f0c9bb048165fe5e4de877550_u256,
            0x2bb8324af6cfc93537a2ad1a445cfd0ca2a71acd7ac41fadbf933c2a51be344d_u256,
        },
    };
    // -Q1:
    const auto nQ1 = -Q1;
    // -Q1 * 16:
    const auto nQ1_16 = ExtPoint{
        {
            0x14191bd65f51663a1d4ad71d8480c3c3260d598aab6ed95681f773abade7fd7a_u256,
            0x299c79589dfb51fd6925fce3a7fc15c441fdafaa24f0d09b7c443befdddde4e5_u256,
        },
        {
            0x1d710ac19a995c6395f33be7f3dcd75e0632a006d196da6b4c9ba78708b6bb78_u256,
            0xcae1001513ae5ddf742aa6dc2f52457d9b14e17765dd74fc098ad06045d434e_u256,
        },
    };
    // -Q1 * 17:
    const auto nQ1_17 = ExtPoint{
        {
            0x11eeb08db4fe0df9d7617f11f5f8f488d643510f825f3730ffb038c84c9260fd_u256,
            0x12bf46039aa40a61762bf97b1bb028cebc6d42e46bbbe67f715eda54808b74c4_u256,
        },
        {
            0x42b65e62de1fd24534db81fd72e7ee832637948c1c466ccb08171e503f23e72_u256,
            0x197a5efb333448885788690df5af2211c1697dd8b7b1f8845b4e30a909d2b0f5_u256,
        },
    };

    {
        // p1*q1 - (-p1*q1) = 0?
        const std::vector<std::pair<AffinePoint, ExtPoint>> pairs{
            {P1, Q1},
            {nP1, Q1},
        };
        EXPECT_EQ(pairing_check(pairs), true);
    }

    {
        // p1*q1 - (p1*-q1) = 0?
        const std::vector<std::pair<AffinePoint, ExtPoint>> pairs{
            {P1, Q1},
            {P1, nQ1},
        };
        EXPECT_EQ(pairing_check(pairs), true);
    }

    {
        // p1*17*q1 - (p1*-q1*16) = 0?
        const std::vector<std::pair<AffinePoint, ExtPoint>> pairs{
            {P1_17, Q1},
            {P1, nQ1_16},
        };
        EXPECT_EQ(pairing_check(pairs), false);
    }

    {
        // p1*17 * q1 - (p1 * -q1*17) = 0?
        const std::vector<std::pair<AffinePoint, ExtPoint>> pairs{
            {P1_17, Q1},
            {P1, nQ1_17},
        };
        EXPECT_EQ(pairing_check(pairs), true);
    }

    // Empty input
    {
        EXPECT_EQ(pairing_check({}), true);
    }
}

TEST(crypto, bn254_pairing_invalid_input)
{
    const std::vector<std::pair<AffinePoint, ExtPoint>> valid_input{{
        {
            0x22980b2e458ec77e258b19ca3a7b46181f63c6536307acae03eea236f6919eeb_u256,
            0x4eab993e2ba2cca2b08c216645e3fbcf80ae67515b2c49806c17b90c9d3cad3_u256,
        },
        {
            {
                0x04bf11ca01483bfa8b34b43561848d28905960114c8ac04049af4b6315a41678_u256,
                0x209dd15ebff5d46c4bd888e51a93cf99a7329636c63514396b4a452003a35bf7_u256,
            },
            {
                0x120a2a4cf30c1bf9845f20c6fe39e07ea2cce61f0c9bb048165fe5e4de877550_u256,
                0x2bb8324af6cfc93537a2ad1a445cfd0ca2a71acd7ac41fadbf933c2a51be344d_u256,
            },
        },
    }};

    EXPECT_EQ(pairing_check(valid_input), false);

    {
        // Point P (G1) not on curve
        auto input = valid_input;
        input[0].first.x = input[0].first.x + Curve::Fp{1};
        EXPECT_EQ(pairing_check(input), std::nullopt);
    }

    {
        // Point Q (G2) not on curve
        auto input = valid_input;
        input[0].second.x[0] = input[0].second.x[0] + Fq{1};
        EXPECT_EQ(pairing_check(input), std::nullopt);
    }

    {
        // Q not in proper group. Q is a member of small subgroup on twisted curve over Fq^2.
        const ExtPoint Q{
            {
                0x13d841ba7ff3c6efd6870c3fea13a3ecab0423af5e4db9c5d28a6b46a05cd57b_u256,
                0x1a2b1eaa7b20faae36d26eff4db6e336c34434b66eded3cc5303d51ae353f478_u256,
            },
            {
                0x2d3e8808aa7a7fffa8f871f10df8d59c6dd725889c46e9136e01cb2465b20723_u256,
                0x1d5224817b8714531fc77e20b975178b1b3044f4b729fa3230db03dc0088ebdb_u256,
            },
        };

        auto input = valid_input;
        input[0].second = Q;
        EXPECT_EQ(pairing_check(input), std::nullopt);
    }
}

TEST(crypto, bn254_pairing_g2_cofactor)
{
    // Points of the twisted curve outside G2: for each prime factor of the cofactor 2p − r,
    // a point of that order and its sum with the G2 generator.
    const ExtPoint points[]{
        // A point of order 10069 and its sum with the G2 generator.
        {{0x217e53a295b38ccb72980e6e444ab1552b5d1b07058c95be6d07cee7c8276e81_u256,
             0x03d636784d915da206fba461b5b2a44c2fb2ff76ccbc9930bc52c8858832d12f_u256},
            {0x2b92bce28056138e7431e6b2c51ad1655de7d0967c3a3d052f868c1f459026cc_u256,
                0x15368adad9c690dd7a726dba728b0d02eeb4f9e93878fe151777e6ba07535a9b_u256}},
        {{0x052099a0fa87f8fa90279b0c1095d3041eafaa130d5bac88087213665003fa7f_u256,
             0x1b6679d81d9754e635ba231572bc6771447f0579c30f754cab3500d0d5d9b19e_u256},
            {0x2b48937d6af72cb7da11fb33208e8dafd7e0b6209f7da57422868b55b378f2cd_u256,
                0x09629e9078e00743dcff4d255ac1c42c50d19b1eb3a9923853e968cb753f938f_u256}},
        // A point of order 5864401 and its sum with the G2 generator.
        {{0x055ec204bd8a23c74c868e754bfc46080567b6dcda279bdd6a7dfc26b385a8ca_u256,
             0x0a5ca693ad0279e299b662f168785fecdbaf4b211a65bb3f3aef80cd6adf874f_u256},
            {0x05161523bef12f5643c2640045e406d14073f49be38311d9aa589b4dc9be51e3_u256,
                0x124210f84a2fe22e78bc64151029168932bada589f92e18f07eb785992f409a7_u256}},
        {{0x0fec474a780e1ff2a1e95813db4a1f2a2383b0d073ba59493527683bb73daca7_u256,
             0x016be0cbaa47b656da85d2d2a4d6199ec2663bc9d678ec95c188f45f634306b3_u256},
            {0x1032695deecfe9cbca727d3306028a88befa86d1345a57e702742fdd6501da99_u256,
                0x0ccdf997bf7c175f1d0715d20662017f1e33ce937858cf5aa2f9aaa94eb3dc4c_u256}},
        // A point of order 1875725156269 and its sum with the G2 generator.
        {{0x08d12246a66eddb6d63f00887e9bd6d6b9c1bad71728fc5e0f914380a58e5ee2_u256,
             0x231cc679b221139558901a0422a3a31209cd9de31aa0c81d66fc40dfbc92f003_u256},
            {0x138133c22d2e3f279ffc739792f2f2bbc57df0d2ebac1df58df25ba1b69b7c20_u256,
                0x0b3e5efeb0e22656d47864289d272552a5eb4a553b8cbbfdda63e1a811005cb3_u256}},
        {{0x2bdd301e9dba5c5a4f614a1a62e970e21e85d3393592848a9a3ed41a5d296f5f_u256,
             0x172b79089bc93758e15413dadf103e549e013c5da543d95b6117ee55ff6a7dbc_u256},
            {0x127b019613966fbb0fe586d7871c1015d953243d55d12a9eba81129ba98d6549_u256,
                0x302eeee09a1aacc49e950e632ca98dd1aefcd32df3e088076a4f52f620a09a83_u256}},
        // A point of order 197620364512881247228717050342013327560683201906968909 and its sum with
        // the G2 generator.
        {{0x0067bb974dd461afddfff3c586ae8c97994b1c18730f65d015992db3011b73b0_u256,
             0x1a94a08b05f39a3a750255a43673e48983f63c5e452708a28c76a4fe6dac3d92_u256},
            {0x1dcf05a33877318f080615fb612cff7f25c47a08c49939d59f680e62de296fbb_u256,
                0x14e2f6fa0d4efb1b6fde867c46622e4a507859dbffc9c0484cb247673104f343_u256}},
        {{0x21674808e2de3a87b605fe5dcb84ace98f42055d2d45195fb9a82f14d24cd7ab_u256,
             0x015d2e635deb03c16e8edd50d1ca1094a2fa12ac037c2af0a40ac9853a63ad7a_u256},
            {0x0ca3c0dee7c18f942b43ab2f92174009a36fd67d9accdede7133a15a9b64d1f0_u256,
                0x2a6c1bf2fff36a05c05a858eefb69e66be71744bef954201c7b3a8cebee6c3ae_u256}},
    };

    for (const auto& q : points)
    {
        const std::pair<AffinePoint, ExtPoint> pairs[]{{{1_u256, 2_u256}, q}};
        EXPECT_EQ(pairing_check(pairs), std::nullopt);
        const std::pair<AffinePoint, ExtPoint> pairs_p0[]{{{}, q}};
        EXPECT_EQ(pairing_check(pairs_p0), std::nullopt);
    }
}

// Case taken from https://www.evm.codes/precompiled
TEST(bn254, evm_codes_example)
{
    // Pair 1
    const auto p1 = AffinePoint{
        0x2cf44499d5d27bb186308b7af7af02ac5bc9eeb6a3d147c186b21fb1b76e18da_u256,
        0x2c0f001f52110ccfe69108924926e45f0b0c868df0e7bde1fe16d3242dc715f6_u256,
    };
    const auto q1 = ExtPoint{
        {
            0x22606845ff186793914e03e21df544c34ffe2f2f3504de8a79d9159eca2d98d9_u256,
            0x1fb19bb476f6b9e44e2a32234da8212f61cd63919354bc06aef31e3cfaff3ebc_u256,
        },
        {
            0x2fe02e47887507adf0ff1743cbac6ba291e66f59be6bd763950bb16041a0a85e_u256,
            0x2bd368e28381e8eccb5fa81fc26cf3f048eea9abfdd85d7ed3ab3698d63e4f90_u256,
        },
    };

    // Pair 2
    const auto p2 = AffinePoint{
        0x0000000000000000000000000000000000000000000000000000000000000001_u256,
        0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd45_u256,
    };
    const auto q2 = ExtPoint{
        {
            0x091058a3141822985733cbdddfed0fd8d6c104e9e9eff40bf5abfef9ab163bc7_u256,
            0x1971ff0471b09fa93caaf13cbf443c1aede09cc4328f5a62aad45f40ec133eb4_u256,
        },
        {
            0x23a8eb0b0996252cb548a4487da97b02422ebc0e834613f954de6c7e0afdc1fc_u256,
            0x2a23af9a5ce2ba2796c1f4e453a370eb0af8c212d9dc9acd8fc02c2e907baea2_u256,
        },
    };

    const std::vector<std::pair<AffinePoint, ExtPoint>> pairs = {{p1, q1}, {p2, q2}};
    const auto result = pairing_check(pairs);

    ASSERT_TRUE(result.has_value()) << "Pairing check should return a value.";
    EXPECT_EQ(result.value(), true) << "Pairing result should be true, matching Solidity.";
}

TEST(bn254, evm_codes_example_changed_order)
{
    // Pair 1
    const auto p1 = AffinePoint{
        0x2cf44499d5d27bb186308b7af7af02ac5bc9eeb6a3d147c186b21fb1b76e18da_u256,
        0x2c0f001f52110ccfe69108924926e45f0b0c868df0e7bde1fe16d3242dc715f6_u256,
    };
    const auto q1 = ExtPoint{
        {
            0x1fb19bb476f6b9e44e2a32234da8212f61cd63919354bc06aef31e3cfaff3ebc_u256,
            0x22606845ff186793914e03e21df544c34ffe2f2f3504de8a79d9159eca2d98d9_u256,
        },
        {
            0x2bd368e28381e8eccb5fa81fc26cf3f048eea9abfdd85d7ed3ab3698d63e4f90_u256,
            0x2fe02e47887507adf0ff1743cbac6ba291e66f59be6bd763950bb16041a0a85e_u256,
        },
    };

    // Pair 2
    const auto p2 = AffinePoint{
        0x0000000000000000000000000000000000000000000000000000000000000001_u256,
        0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd45_u256,
    };
    const auto q2 = ExtPoint{
        {
            0x1971ff0471b09fa93caaf13cbf443c1aede09cc4328f5a62aad45f40ec133eb4_u256,
            0x091058a3141822985733cbdddfed0fd8d6c104e9e9eff40bf5abfef9ab163bc7_u256,
        },
        {
            0x2a23af9a5ce2ba2796c1f4e453a370eb0af8c212d9dc9acd8fc02c2e907baea2_u256,
            0x23a8eb0b0996252cb548a4487da97b02422ebc0e834613f954de6c7e0afdc1fc_u256,
        },
    };

    const std::vector<std::pair<AffinePoint, ExtPoint>> pairs = {{p1, q1}, {p2, q2}};
    const auto result = pairing_check(pairs);

    ASSERT_TRUE(!result.has_value())
        << "Pairing check should not return value. Modified points are not on twisted curve.";
}
