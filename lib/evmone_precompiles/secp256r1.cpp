// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2025 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#include "secp256r1.hpp"
#include "mul_mont_adx.hpp"

namespace evmone::crypto::secp256r1
{
namespace
{
/// The odd multiples G, 3G, …, 127G of the generator, for the width-8 NAF of u₁.
constexpr std::array<AffinePoint, 64> G_MULTIPLES{{
    {0x6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296_u256,
        0x4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5_u256},
    {0x5ecbe4d1a6330a44c8f7ef951d4bf165e6c6b721efada985fb41661bc6e7fd6c_u256,
        0x8734640c4998ff7e374b06ce1a64a2ecd82ab036384fb83d9a79b127a27d5032_u256},
    {0x51590b7a515140d2d784c85608668fdfef8c82fd1f5be52421554a0dc3d033ed_u256,
        0xe0c17da8904a727d8ae1bf36bf8a79260d012f00d4d80888d1d0bb44fda16da4_u256},
    {0x8e533b6fa0bf7b4625bb30667c01fb607ef9f8b8a80fef5b300628703187b2a3_u256,
        0x73eb1dbde03318366d069f83a6f5900053c73633cb041b21c55e1a86c1f400b4_u256},
    {0xea68d7b6fedf0b71878938d51d71f8729e0acb8c2c6df8b3d79e8a4b90949ee0_u256,
        0x2a2744c972c9fce787014a964a8ea0c84d714feaa4de823fe85a224a4dd048fa_u256},
    {0x3ed113b7883b4c590638379db0c21cda16742ed0255048bf433391d374bc21d1_u256,
        0x9099209accc4c8a224c843afa4f4c68a090d04da5e9889dae2f8eefce82a3740_u256},
    {0x177c837ae0ac495a61805df2d85ee2fc792e284b65ead58a98e15d9d46072c01_u256,
        0x63bb58cd4ebea558a24091adb40f4e7226ee14c3a1fb4df39c43bbe2efc7bfd8_u256},
    {0xf0454dc6971abae7adfb378999888265ae03af92de3a0ef163668c63e59b9d5f_u256,
        0xb5b93ee3592e2d1f4e6594e51f9643e62a3b21ce75b5fa3f47e59cde0d034f36_u256},
    {0x47776904c0f1cc3a9c0984b66f75301a5fa68678f0d64af8ba1abce34738a73e_u256,
        0xaa005ee6b5b957286231856577648e8381b2804428d5733f32f787ff71f1fcdc_u256},
    {0xcb6d2861102c0c25ce39b7c17108c507782c452257884895c1fc7b74ab03ed83_u256,
        0x58d7614b24d9ef515c35e7100d6d6ce4a496716e30fa3e03e39150752bcecdaa_u256},
    {0x3250fcf686637c7b2e4ac86eb473bca53a582139f42b1523fd76364e67399e83_u256,
        0x42e7c342667d359397b3090d1d7eb88c897cd3c33b566a8215de24a071d48c09_u256},
    {0x0e91c7239c2640d7d28a3e39d4583fa63c0bc0a5df64a4fe672e573045ca7896_u256,
        0x5df65c3b550dba221a22733bb8e0bd6d7e68833575e7a5ae138046543140ad55_u256},
    {0x3a67e2554b0c0bb685f4f52d8c07fa8441652fc5b76f1b2484a4dc45f200d687_u256,
        0x27d0f1872f1fcf4326daf267163afb0d8c188af735a7618aa9ed16b302f79324_u256},
    {0x184ffa5819d80d51deba2fac4611f378576355bd683e54abf2e201173b0883d1_u256,
        0xc0a66e276688f359a4c6d90826cb999545bdeccc63f0491620d242c260906e6f_u256},
    {0xd6d33adefa195b07a7c36da090853b8cfd8cd1c688b58a41dedd693d1c784def_u256,
        0x84aaba16ee195d7e3f78245f558a5dcb09a166ab4b95eded550c124593d1bca6_u256},
    {0x301d9e502dc7e05da85da026a7ae9aa0fac9db7d52a95b3e3e3f9aa0a1b45b8b_u256,
        0x6551b6f6b3061223e0d23c026b017d72298d9ae46887ca61d58db6aea17ee267_u256},
    {0x9807d699fcd81356fa9aa25b89d9d34ea03b0a533aa872fd65c100f3cb2cd793_u256,
        0xc2a59cdccab11bf286a01a4d1d091b2fffe630b96c5878532f6bf92479634af4_u256},
    {0xd58d4a589ed27d168ffa3ad7326c48ca94e8e1fe92af9700a12d389033bb291a_u256,
        0xd45514d102726b8576ea92632dc7fef667271c163b034979a5b0c9c6f586b9d5_u256},
    {0x419a6a646ddb817dd6b0978611a826aae0d21379246bfd4473a92894502b3348_u256,
        0x332544cf1102f584545c9fb1954c2fd513c6d072f3dee1e2db1d6c81b09214b2_u256},
    {0x22a682f7c3996d4d42014976a179046e547b942dd2d138d4a0c199ddfb2776c4_u256,
        0x4f4606b0102223eeb918c9835a54356c979dcc310265b0685347f649cbaa285d_u256},
    {0x67a6bec240dee0651cf258d2e6cfe8aa6067c5c3d4175a593a7de694995d2fa2_u256,
        0xde692b7022d131586c249b49464d44991542c7ee209aca6c49c24ce1441feed5_u256},
    {0x986ae2506f1ff104d04230861d8f4b498f4bc4c6d009b30f7544dc129b82d28d_u256,
        0x003cccc0a6460e0ae328a4d97d3c7b61d86fc6289c189f2525110c441bb07e97_u256},
    {0xa891d06670bde99b3ecd0f5ddff0672e0f5f609edd29d6d979c78080fae0ba03_u256,
        0xb596cd922cbfa1c1419a88c4033c1ce71c6b38f0feb0f2ccefc3edc8166934ae_u256},
    {0x42c315cc48958708595361ea83071bbcdd5b31583e19066d51d689227b1c0d7c_u256,
        0x649a61ce571b95852914d1dfbb7a799074f1a1e1eb87f164d6c4a72bb2f9b1b9_u256},
    {0xf785b0e098068875bb22b146866e6c0528fb7ea9758fd4fd7d228ce6a5674455_u256,
        0x73fdb0bf6080da6ee15c767f0d9f5b414b04b6fd5f3aa60ae7bc490c10d62408_u256},
    {0x672c4a514d9de43eaadee6863c1d68bc95f7eb56e81008ff044360f0018e22b1_u256,
        0x548c7e9196a25bfe611de5a4ace203f7136246589704d9419935399191f37104_u256},
    {0x6f01bd49c9d952455a47802254b88039982b1ca78de9b983f126ec9f7449d036_u256,
        0x1562080ff1d5deab11a0f21a608776cea78551bfc3749b08360233dd989e17db_u256},
    {0x079dba7ba068c9267571a109fe7fea2cc2a595b762c1eadadec1dff7df6e60a0_u256,
        0xdc1e19b743d4d1811d223f9d2a9588ab83eb2df35751a397fb0da5aeb4824dea_u256},
    {0xc116e30ebb4d2865126d45a8ea907f86289d406e2d6c6bd88abd97b1d0f56077_u256,
        0xe9478823c35b30c2b8b16d9bb13b87657d5bd5e89e59c8c5313fd7fda410c206_u256},
    {0x665f1a6ffe0c6437765b2784fca9bdf7e50941119e8dc8eca2b6ea0e0faa4b45_u256,
        0x490e2ca49ffd18c26e8cca29f7eac37f7dede5bf81e215bc6e25a6602b7f4ccf_u256},
    {0x059ccb19edd3da9a2d3a6b3d8d9900013e7910a08b724fd55939ac380d32af0e_u256,
        0xbb6ad7eccad49159da65281b9345638e1621f7a33956cecd928e1e3c97fe91d1_u256},
    {0x6a9501d85bf5dc802a1f28a08acc7d8fdf53c8af01a7cd3832a290825d8bdac1_u256,
        0xca640ad19347374381c6c6e44a3c56a3f8461b5c697a6f3530aff53d5f1ef1a3_u256},
    {0x34325dcb458d8e5b343d0535537dd5e09c7046afcbf39f6611aa2ec254ea3410_u256,
        0x8568d1dc5029554796cd238c49676718794deb3ead76feb86f3b1601f3c869c9_u256},
    {0x2d27033cb622fa8ceaef897b52466883a46a6529ce596ff8d916cd0b10a6483c_u256,
        0xea177493148e92a4d0123f6d098326882a05d594ab147bf9599a4bf4edc331b2_u256},
    {0x52910a011565810be90d03a299cb55851bab33236b7459b21db82b9f5c1874fe_u256,
        0xe3d03339f660528d511c2b1865bcdfd105490ffc4c597233dd2b2504ca42a562_u256},
    {0x6e4b20574af29f6aaa5d897cf601dc0a9fae27b0bff2a1da8b49bb9d9260e969_u256,
        0x61d496eea86c4f2646d7eaad0896b1d23e937c54efd04659c0ac3c58afa16213_u256},
    {0x392c4bba3e6106244457d51dbb46a198d62b953bef294a1336920e63cc4940cd_u256,
        0xe50c821ad6af849db3c3d7bf6b594c91fcfd8679568822095fded58287146bd2_u256},
    {0x8d435a0fdd81431f3e1cd4eed443240561a043cd71bbd4fc6cd5ed29e021934b_u256,
        0xbcd8433681b32c85532912cb2a67107608f9ce9475feeb9b968f1ceceaa1d1ac_u256},
    {0x5821b002dba277251a9d18eb72d5c720f4efe021b38029c017d871340893be7b_u256,
        0x23ec12d67a538534df9b62f63fff5866869c04f125ded1c31bbe9540e59f2363_u256},
    {0xdbd2f3d34beebf77121ef296d3aea625624289e1dcb58b8bd4dbc74df0222957_u256,
        0x94a16bbe7e5762d0eb3e890abc26ed34587e52133edb809e3e344b3b3838fb9f_u256},
    {0xd829ab2d2eed358c8464c3093dc72e911e2a1b96700bb9b12cdcf0c2a8a3b072_u256,
        0x3ec1bbe459cae899e1f6c7be2a598059166273e2d406aaf7cf3bc0b0b543775e_u256},
    {0x8ff01da682fdda5761e3fe0285630a57631e6eddfe1aa0bd28b945c867e045e8_u256,
        0x3be3b91ef709bc92645291e2e58038b472565cec7b0f557f5e039b1b1b7d52d8_u256},
    {0x84d067191caffc0e3fbea9cf65bdd242a942f1f95dab91751f97fea1c9f64e8b_u256,
        0xd8c9d818f5b6ea38c68bfd91caf3f8b361304a7c351ef683c46fbcd4b30900d9_u256},
    {0xd2b3ef863cbff9c5f49d996faee486879433543b9d296f1c672fc426889334fc_u256,
        0x566d7e001025a8ee5b046629035cf83c921ba797f1b1baebd4511c8e8e2f4f0e_u256},
    {0xfc8b9e62fd84b49a3e70b728e31a34fa21b5fa95141f580fc96a49751f461042_u256,
        0xd5b4287a2a5816f78bfc86cb0b63b6086da77b7c5a014ab0f51db6524f3d820d_u256},
    {0x07a1e7e2c7de6ba130c619436dd3f71ef240907ebc70710189c4cc1d387738ca_u256,
        0x9cfc4945aa3fd5ffb2828204cb47806d03123fe158e45dd241a8d7714d3c7049_u256},
    {0xd73fc6300614a355414994e1dc29a3c6e55acd833679e294291d9c0ab90a4a9d_u256,
        0x03ed6f0e2cd69c0db1b71c30ce01e631c0d43d8000c8879231dd941178e83eb1_u256},
    {0xdabd62029b4d0d1329f9e1eba1a2b0c0edf5380bdd4388c88aa17c957d462774_u256,
        0x9ac784cdc8ad3fcd31cb988965424681cc263496d577e42eed0cc412a77ea93f_u256},
    {0x20668209714547d0b6bd8a416b9faa62b067b13cd17fe6d3bf1949e634bf9a19_u256,
        0x113ca8c80168fe5dde5738a8930de06da1fd67f8aa682fbd076a4965a9d1fd83_u256},
    {0x21508b35b4afe0f01ad0857e7e1dbcc749688dc911e3a74c8a0e83174c8c609c_u256,
        0xe2f8f5d3f58be2cd83681e414ad64ae98ccd53fc446fe12d9408df4140f7fcb5_u256},
    {0xcfc746589e4a140785b3bf94c7269ad1b17ad259fbe717c276ae0b0e749833af_u256,
        0x9ee25d020b5be979be4f9367e271322ce8a1006aef0e41f611e7bb1930978ef8_u256},
    {0x99f888ff112b3f5d6033c6114f7232d6f379987131d5ed297f3fb1c1fc2aabf6_u256,
        0x5d6cb14380271b234f3531d93f8b3a2de4bfa2b0706ac282fc983789dfce6f67_u256},
    {0xd4cf299b52904a6770a8313e6db1fe12fff59bdc9abbc3aa496bbc6162ab6cc2_u256,
        0xfc494ce7a52a4c83e4d8a1135f292428ffed4546c22d751ef9346544e51769f9_u256},
    {0xf9c1c90b9aac1fc3e77a915d28dedac2d897e7a5fc7d75bbd4ea99cfe649ce7f_u256,
        0x7c7deb67a844cd3842429ee2ef2f1a7f144bec235d38d3dcab113c2dfa54a06b_u256},
    {0x05949c0407257fa172399f899019993b5700d21eb9a176240432191239585f43_u256,
        0xbdf1d7ea1dc3975645dff17312db17599bf0d4e8dc71f1d907401e7bf7233606_u256},
    {0x3fc424067a1f679b0fe2c0ae1093724f6233002be8063cb1cad2cccdb85b089e_u256,
        0x5bb243009e581be52aedbb47eda98d26cf9fc800f7934c9466aaaef8c6629ecf_u256},
    {0x95e3476b96a9454d467d26bf88c13fd78e4100d7f5b4bfe1a73c1a3004d85e13_u256,
        0x4676645ea10f7550a88dcbf9f340e0ec4043f9d4c830228e9bfd92a132b7bcca_u256},
    {0x49efa5f0a3978fe38f6e6637ecb67bba03cbb8d52209b18df4bc4671406b50e4_u256,
        0x8551c53605e934529148ff2bac153b350bd2e06acb555371b7210c6a6deef872_u256},
    {0xf9d9f00c0c3d104845bd77200497c5b072850383b2b91283a697ef313de16f2d_u256,
        0x0ddee1f404154e79473f886a537b8fcd4d99ef6db92b6cba85f8e9d1a4c34e09_u256},
    {0x050f1973f020476859f33217266fa0af41af2eae2ba4b223d19c9b1d4d5a20c5_u256,
        0xe3a723ef8d64df2ad1fea9a5a272feaf13d0e0a9b6b540aeb02b3a1092e16df0_u256},
    {0xe78e6b2aff0e7073d9aa4cfc8af6741bbec04e4db26cd86eada7e96300cb7a69_u256,
        0x14442eb0e6c87bde9e36a299addaeea8c3042b42b0496b7d3b68ea73311638c8_u256},
    {0x811a6c2bd2a547d0dd84747297fec47719e7c3f9b0024f027c2b237be99aac39_u256,
        0xa9230acbd163d0cb1524a0f5ea4bfed6058cec6f18368f72a12aa0c4d083ff64_u256},
    {0x8ac7e1b94ed385ded83b1b497c1538c6e827db6eec05db6dec9b2d3732248956_u256,
        0x2bc15c273913ccb57067cfd8e2448a486444f1bfc89743d801754c4aadb1e63c_u256},
    {0x534d45db6baca8e2d2a5d0a765f16013a8d4eb58c6aaad3567cebdfac42d623c_u256,
        0xfad669c89a2a54e44154357f992ccec8eef093e0f23a631d17fdf664419e500c_u256},
}};

#ifdef __x86_64__
/// The curve with the field multiplication kernels inlined. Requires the BMI2 and ADX instructions.
struct CurveAdx : Curve
{
    using Fp = ecc::FieldElement<FpSpec, ModArithAdx<FpSpec::ORDER>>;
};

/// The G_MULTIPLES of CurveAdx.
constexpr auto G_MULTIPLES_ADX =
    std::bit_cast<std::array<ecc::AffinePoint<CurveAdx>, G_MULTIPLES.size()>>(G_MULTIPLES);
#endif

template <typename C>
bool is_on_curve(const ecc::AffinePoint<C>& p) noexcept
{
    static constexpr typename C::Fp A{C::A};
    static constexpr typename C::Fp B{C::B};
    return sqr(p.y) == sqr(p.x) * p.x + A * p.x + B;
}

/// Verifies the signature on the curve C, given the odd multiples of G (see ecc::as_point()).
template <typename C, typename T>
bool verify(const std::array<T, G_MULTIPLES.size()>& g_multiples, const ethash::hash256& h,
    const uint256& r, const uint256& s, const uint256& qx, const uint256& qy) noexcept
{
    // The implementation follows "Elliptic Curve Digital Signature Algorithm"
    // https://en.wikipedia.org/wiki/Elliptic_Curve_Digital_Signature_Algorithm#Signature_verification_algorithm
    // but EIP-7951 spec is also a good source:
    // https://eips.ethereum.org/EIPS/eip-7951#signature-verification-algorithm

    // 1. Validate r and s are within [1, n-1].
    // TODO: The r == 0 and s == 0 checks are redundant in practice: s = 0 gives s⁻¹ = 0 and R at
    //       infinity, and r = 0 is accepted only if x(u₁×G) = 0, which takes a discrete logarithm.
    if (r == 0 || r >= C::ORDER || s == 0 || s >= C::ORDER)
        return false;

    // Check that Q is not equal to the identity element O, and its coordinates are otherwise valid.
    if (qx >= C::FIELD_PRIME || qy >= C::FIELD_PRIME)
        return false;
    const ecc::AffinePoint<C> Q{typename C::Fp{qx}, typename C::Fp{qy}};
    if (Q == 0)  // TODO: Redundant, (0, 0) fails is_on_curve() because b ≠ 0.
        return false;

    // Check that Q lies on the curve.
    if (!is_on_curve(Q))
        return false;

    static constexpr ModArith n{C::ORDER};

    // 3. Let z be the Lₙ leftmost bits of e = HASH(m).
    static_assert(C::ORDER > 1_u256 << 255);
    const auto z = intx::be::load<uint256>(h.bytes);

    // 4. Calculate u₁ = zs⁻¹ mod n and u₂ = rs⁻¹ mod n.
    const auto s_inv = n.inv(n.to_internal(s));
    const auto u1 = n.from_internal(n.mul(n.to_internal(z), s_inv));
    const auto u2 = n.from_internal(n.mul(n.to_internal(r), s_inv));

    // 5. Calculate the curve point R = (x₁, y₁) = u₁×G + u₂×Q.
    const auto R = msm(u1, g_multiples, u2, Q);

    //    If R is at infinity, the signature is invalid.
    if (R == 0)
        return false;

    // 6. The signature is valid if r ≡ x₁ (mod n), i.e. x₁ = r or x₁ = r + n because x₁ < p < 2n.
    //    R is Jacobian with X = x₁⋅Z², so compare X with r⋅Z² instead of inverting Z.
    static constexpr auto P_MINUS_N = C::FIELD_PRIME - C::ORDER;
    static_assert(C::ORDER < C::FIELD_PRIME && P_MINUS_N < C::ORDER, "requires n < p < 2n");
    const auto zz = sqr(R.z);
    if (R.x == typename C::Fp{r} * zz) [[likely]]  // x₁ = r
        return true;
    return r < P_MINUS_N && R.x == typename C::Fp{r + C::ORDER} * zz;  // x₁ = r + n if r + n < p
}
}  // namespace

bool verify(const ethash::hash256& h, const uint256& r, const uint256& s, const uint256& qx,
    const uint256& qy) noexcept
{
#ifdef __x86_64__
    // Both curve types read the table of CurveAdx, so that the program has one table: with the
    // table of Curve, GCC would copy each point converted in the faster code path to the stack.
    if (cpu_has_adx)
        return verify<CurveAdx>(G_MULTIPLES_ADX, h, r, s, qx, qy);
    return verify<Curve>(G_MULTIPLES_ADX, h, r, s, qx, qy);
#else
    return verify<Curve>(G_MULTIPLES, h, r, s, qx, qy);
#endif
}
}  // namespace evmone::crypto::secp256r1
