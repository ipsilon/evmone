// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2023 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#include "secp256k1.hpp"
#include "keccak.hpp"
#include "mul_mont_adx.hpp"

namespace evmone::crypto::secp256k1
{
namespace
{
/// The odd multiples G, 3G, …, 127G of the generator, for the width-8 NAF of u1.
constexpr std::array<AffinePoint, 64> G_MULTIPLES{{
    {0x79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798_u256,
        0x483ada7726a3c4655da4fbfc0e1108a8fd17b448a68554199c47d08ffb10d4b8_u256},
    {0xf9308a019258c31049344f85f89d5229b531c845836f99b08601f113bce036f9_u256,
        0x388f7b0f632de8140fe337e62a37f3566500a99934c2231b6cb9fd7584b8e672_u256},
    {0x2f8bde4d1a07209355b4a7250a5c5128e88b84bddc619ab7cba8d569b240efe4_u256,
        0xd8ac222636e5e3d6d4dba9dda6c9c426f788271bab0d6840dca87d3aa6ac62d6_u256},
    {0x5cbdf0646e5db4eaa398f365f2ea7a0e3d419b7e0330e39ce92bddedcac4f9bc_u256,
        0x6aebca40ba255960a3178d6d861a54dba813d0b813fde7b5a5082628087264da_u256},
    {0xacd484e2f0c7f65309ad178a9f559abde09796974c57e714c35f110dfc27ccbe_u256,
        0xcc338921b0a7d9fd64380971763b61e9add888a4375f8e0f05cc262ac64f9c37_u256},
    {0x774ae7f858a9411e5ef4246b70c65aac5649980be5c17891bbec17895da008cb_u256,
        0xd984a032eb6b5e190243dd56d7b7b365372db1e2dff9d6a8301d74c9c953c61b_u256},
    {0xf28773c2d975288bc7d1d205c3748651b075fbc6610e58cddeeddf8f19405aa8_u256,
        0x0ab0902e8d880a89758212eb65cdaf473a1a06da521fa91f29b5cb52db03ed81_u256},
    {0xd7924d4f7d43ea965a465ae3095ff41131e5946f3c85f79e44adbcf8e27e080e_u256,
        0x581e2872a86c72a683842ec228cc6defea40af2bd896d3a5c504dc9ff6a26b58_u256},
    {0xdefdea4cdb677750a420fee807eacf21eb9898ae79b9768766e4faa04a2d4a34_u256,
        0x4211ab0694635168e997b0ead2a93daeced1f4a04a95c0f6cfb199f69e56eb77_u256},
    {0x2b4ea0a797a443d293ef5cff444f4979f06acfebd7e86d277475656138385b6c_u256,
        0x85e89bc037945d93b343083b5a1c86131a01f60c50269763b570c854e5c09b7a_u256},
    {0x352bbf4a4cdd12564f93fa332ce333301d9ad40271f8107181340aef25be59d5_u256,
        0x321eb4075348f534d59c18259dda3e1f4a1b3b2e71b1039c67bd3d8bcf81998c_u256},
    {0x2fa2104d6b38d11b0230010559879124e42ab8dfeff5ff29dc9cdadd4ecacc3f_u256,
        0x02de1068295dd865b64569335bd5dd80181d70ecfc882648423ba76b532b7d67_u256},
    {0x9248279b09b4d68dab21a9b066edda83263c3d84e09572e269ca0cd7f5453714_u256,
        0x73016f7bf234aade5d1aa71bdea2b1ff3fc0de2a887912ffe54a32ce97cb3402_u256},
    {0xdaed4f2be3a8bf278e70132fb0beb7522f570e144bf615c07e996d443dee8729_u256,
        0xa69dce4a7d6c98e8d4a1aca87ef8d7003f83c230f3afa726ab40e52290be1c55_u256},
    {0xc44d12c7065d812e8acf28d7cbb19f9011ecd9e9fdf281b0e6a3b5e87d22e7db_u256,
        0x2119a460ce326cdc76c45926c982fdac0e106e861edf61c5a039063f0e0e6482_u256},
    {0x6a245bf6dc698504c89a20cfded60853152b695336c28063b61c65cbd269e6b4_u256,
        0xe022cf42c2bd4a708b3f5126f16a24ad8b33ba48d0423b6efd5e6348100d8a82_u256},
    {0x1697ffa6fd9de627c077e3d2fe541084ce13300b0bec1146f95ae57f0d0bd6a5_u256,
        0xb9c398f186806f5d27561506e4557433a2cf15009e498ae7adee9d63d01b2396_u256},
    {0x605bdb019981718b986d0f07e834cb0d9deb8360ffb7f61df982345ef27a7479_u256,
        0x02972d2de4f8d20681a78d93ec96fe23c26bfae84fb14db43b01e1e9056b8c49_u256},
    {0x62d14dab4150bf497402fdc45a215e10dcb01c354959b10cfe31c7e9d87ff33d_u256,
        0x80fc06bd8cc5b01098088a1950eed0db01aa132967ab472235f5642483b25eaf_u256},
    {0x80c60ad0040f27dade5b4b06c408e56b2c50e9f56b9b8b425e555c2f86308b6f_u256,
        0x1c38303f1cc5c30f26e66bad7fe72f70a65eed4cbe7024eb1aa01f56430bd57a_u256},
    {0x7a9375ad6167ad54aa74c6348cc54d344cc5dc9487d847049d5eabb0fa03c8fb_u256,
        0x0d0e3fa9eca8726909559e0d79269046bdc59ea10c70ce2b02d499ec224dc7f7_u256},
    {0xd528ecd9b696b54c907a9ed045447a79bb408ec39b68df504bb51f459bc3ffc9_u256,
        0xeecf41253136e5f99966f21881fd656ebc4345405c520dbc063465b521409933_u256},
    {0x049370a4b5f43412ea25f514e8ecdad05266115e4a7ecb1387231808f8b45963_u256,
        0x758f3f41afd6ed428b3081b0512fd62a54c3f3afbb5b6764b653052a12949c9a_u256},
    {0x77f230936ee88cbbd73df930d64702ef881d811e0e1498e2f1c13eb1fc345d74_u256,
        0x958ef42a7886b6400a08266e9ba1b37896c95330d97077cbbe8eb3c7671c60d6_u256},
    {0xf2dac991cc4ce4b9ea44887e5c7c0bce58c80074ab9d4dbaeb28531b7739f530_u256,
        0xe0dedc9b3b2f8dad4da1f32dec2531df9eb5fbeb0598e4fd1a117dba703a3c37_u256},
    {0x463b3d9f662621fb1b4be8fbbe2520125a216cdfc9dae3debcba4850c690d45b_u256,
        0x5ed430d78c296c3543114306dd8622d7c622e27c970a1de31cb377b01af7307e_u256},
    {0xf16f804244e46e2a09232d4aff3b59976b98fac14328a2d1a32496b49998f247_u256,
        0xcedabd9b82203f7e13d206fcdf4e33d92a6c53c26e5cce26d6579962c4e31df6_u256},
    {0xcaf754272dc84563b0352b7a14311af55d245315ace27c65369e15f7151d41d1_u256,
        0xcb474660ef35f5f2a41b643fa5e460575f4fa9b7962232a5c32f908318a04476_u256},
    {0x2600ca4b282cb986f85d0f1709979d8b44a09c07cb86d7c124497bc86f082120_u256,
        0x4119b88753c15bd6a693b03fcddbb45d5ac6be74ab5f0ef44b0be9475a7e4b40_u256},
    {0x7635ca72d7e8432c338ec53cd12220bc01c48685e24f7dc8c602a7746998e435_u256,
        0x091b649609489d613d1d5e590f78e6d74ecfc061d57048bad9e76f302c5b9c61_u256},
    {0x754e3239f325570cdbbf4a87deee8a66b7f2b33479d468fbc1a50743bf56cc18_u256,
        0x0673fb86e5bda30fb3cd0ed304ea49a023ee33d0197a695d0c5d98093c536683_u256},
    {0xe3e6bd1071a1e96aff57859c82d570f0330800661d1c952f9fe2694691d9b9e8_u256,
        0x59c9e0bba394e76f40c0aa58379a3cb6a5a2283993e90c4167002af4920e37f5_u256},
    {0x186b483d056a033826ae73d88f732985c4ccb1f32ba35f4b4cc47fdcf04aa6eb_u256,
        0x3b952d32c67cf77e2e17446e204180ab21fb8090895138b4a4a797f86e80888b_u256},
    {0xdf9d70a6b9876ce544c98561f4be4f725442e6d2b737d9c91a8321724ce0963f_u256,
        0x55eb2dafd84d6ccd5f862b785dc39d4ab157222720ef9da217b8c45cf2ba2417_u256},
    {0x5edd5cc23c51e87a497ca815d5dce0f8ab52554f849ed8995de64c5f34ce7143_u256,
        0xefae9c8dbc14130661e8cec030c89ad0c13c66c0d17a2905cdc706ab7399a868_u256},
    {0x290798c2b6476830da12fe02287e9e777aa3fba1c355b17a722d362f84614fba_u256,
        0xe38da76dcd440621988d00bcf79af25d5b29c094db2a23146d003afd41943e7a_u256},
    {0xaf3c423a95d9f5b3054754efa150ac39cd29552fe360257362dfdecef4053b45_u256,
        0xf98a3fd831eb2b749a93b0e6f35cfb40c8cd5aa667a15581bc2feded498fd9c6_u256},
    {0x766dbb24d134e745cccaa28c99bf274906bb66b26dcf98df8d2fed50d884249a_u256,
        0x744b1152eacbe5e38dcc887980da38b897584a65fa06cedd2c924f97cbac5996_u256},
    {0x59dbf46f8c94759ba21277c33784f41645f7b44f6c596a58ce92e666191abe3e_u256,
        0xc534ad44175fbc300f4ea6ce648309a042ce739a7919798cd85e216c4a307f6e_u256},
    {0xf13ada95103c4537305e691e74e9a4a8dd647e711a95e73cb62dc6018cfd87b8_u256,
        0xe13817b44ee14de663bf4bc808341f326949e21a6a75c2570778419bdaf5733d_u256},
    {0x7754b4fa0e8aced06d4167a2c59cca4cda1869c06ebadfb6488550015a88522c_u256,
        0x30e93e864e669d82224b967c3020b8fa8d1e4e350b6cbcc537a48b57841163a2_u256},
    {0x948dcadf5990e048aa3874d46abef9d701858f95de8041d2a6828c99e2262519_u256,
        0xe491a42537f6e597d5d28a3224b1bc25df9154efbd2ef1d2cbba2cae5347d57e_u256},
    {0x7962414450c76c1689c7b48f8202ec37fb224cf5ac0bfa1570328a8a3d7c77ab_u256,
        0x100b610ec4ffb4760d5c1fc133ef6f6b12507a051f04ac5760afa5b29db83437_u256},
    {0x3514087834964b54b15b160644d915485a16977225b8847bb0dd085137ec47ca_u256,
        0xef0afbb2056205448e1652c48e8127fc6039e77c15c2378b7e7d15a0de293311_u256},
    {0xd3cc30ad6b483e4bc79ce2c9dd8bc54993e947eb8df787b442943d3f7b527eaf_u256,
        0x8b378a22d827278d89c5e9be8f9508ae3c2ad46290358630afb34db04eede0a4_u256},
    {0x1624d84780732860ce1c78fcbfefe08b2b29823db913f6493975ba0ff4847610_u256,
        0x68651cf9b6da903e0914448c6cd9d4ca896878f5282be4c8cc06e2a404078575_u256},
    {0x733ce80da955a8a26902c95633e62a985192474b5af207da6df7b4fd5fc61cd4_u256,
        0xf5435a2bd2badf7d485a4d8b8db9fcce3e1ef8e0201e4578c54673bc1dc5ea1d_u256},
    {0x15d9441254945064cf1a1c33bbd3b49f8966c5092171e699ef258dfab81c045c_u256,
        0xd56eb30b69463e7234f5137b73b84177434800bacebfc685fc37bbe9efe4070d_u256},
    {0xa1d0fcf2ec9de675b612136e5ce70d271c21417c9d2b8aaaac138599d0717940_u256,
        0xedd77f50bcb5a3cab2e90737309667f2641462a54070f3d519212d39c197a629_u256},
    {0xe22fbe15c0af8ccc5780c0735f84dbe9a790badee8245c06c7ca37331cb36980_u256,
        0x0a855babad5cd60c88b430a69f53a1a7a38289154964799be43d06d77d31da06_u256},
    {0x311091dd9860e8e20ee13473c1155f5f69635e394704eaa74009452246cfa9b3_u256,
        0x66db656f87d1f04fffd1f04788c06830871ec5a64feee685bd80f0b1286d8374_u256},
    {0x34c1fd04d301be89b31c0442d3e6ac24883928b45a9340781867d4232ec2dbdf_u256,
        0x09414685e97b1b5954bd46f730174136d57f1ceeb487443dc5321857ba73abee_u256},
    {0xf219ea5d6b54701c1c14de5b557eb42a8d13f3abbcd08affcc2a5e6b049b8d63_u256,
        0x4cb95957e83d40b0f73af4544cccf6b1f4b08d3c07b27fb8d8c2962a400766d1_u256},
    {0xd7b8740f74a8fbaab1f683db8f45de26543a5490bca627087236912469a0b448_u256,
        0xfa77968128d9c92ee1010f337ad4717eff15db5ed3c049b3411e0315eaa4593b_u256},
    {0x32d31c222f8f6f0ef86f7c98d3a3335ead5bcd32abdd94289fe4d3091aa824bf_u256,
        0x5f3032f5892156e39ccd3d7915b9e1da2e6dac9e6f26e961118d14b8462e1661_u256},
    {0x7461f371914ab32671045a155d9831ea8793d77cd59592c4340f86cbc18347b5_u256,
        0x8ec0ba238b96bec0cbdddcae0aa442542eee1ff50c986ea6b39847b3cc092ff6_u256},
    {0xee079adb1df1860074356a25aa38206a6d716b2c3e67453d287698bad7b2b2d6_u256,
        0x8dc2412aafe3be5c4c5f37e0ecc5f9f6a446989af04c4e25ebaac479ec1c8c1e_u256},
    {0x16ec93e447ec83f0467b18302ee620f7e65de331874c9dc72bfd8616ba9da6b5_u256,
        0x5e4631150e62fb40d0e8c2a7ca5804a39d58186a50e497139626778e25b0674d_u256},
    {0xeaa5f980c245f6f038978290afa70b6bd8855897f98b6aa485b96065d537bd99_u256,
        0xf65f5d3e292c2e0819a528391c994624d784869d7e6ea67fb18041024edc07dc_u256},
    {0x078c9407544ac132692ee1910a02439958ae04877151342ea96c4b6b35a49f51_u256,
        0xf3e0319169eb9b85d5404795539a5e68fa1fbd583c064d2462b675f194a3ddb4_u256},
    {0x494f4be219a1a77016dcd838431aea0001cdc8ae7a6fc688726578d9702857a5_u256,
        0x42242a969283a5f339ba7f075e36ba2af925ce30d767ed6e55f4b031880d562c_u256},
    {0xa598a8030da6d86c6bc7f2f5144ea549d28211ea58faa70ebf4c1e665c1fe9b5_u256,
        0x204b5d6f84822c307e4b4a7140737aec23fc63b65b35f86a10026dbd2d864e6b_u256},
    {0xc41916365abb2b5d09192f5f2dbeafec208f020f12570a184dbadc3e58595997_u256,
        0x04f14351d0087efa49d245b328984989d5caf9450f34bfc0ed16e96b58fa9913_u256},
    {0x841d6063a586fa475a724604da03bc5b92a2e0d2e0a36acfe4c73a5514742881_u256,
        0x073867f59c0659e81904f9a1c7543698e62562d6744c169ce7a36de01a8d6154_u256},
}};

/// The images (βx, y) of G_MULTIPLES under the endomorphism.
constexpr auto G_ENDO_MULTIPLES = [] {
    std::array<AffinePoint, G_MULTIPLES.size()> r;
    for (size_t i = 0; i < r.size(); ++i)
        r[i] = {Curve::BETA * G_MULTIPLES[i].x, G_MULTIPLES[i].y};
    return r;
}();

#ifdef __x86_64__
/// The curve with the field multiplication kernel inlined. Requires the BMI2 and ADX instructions.
struct CurveAdx : Curve
{
    using Fp = ecc::FieldElement<FpSpec, ModArithAdx<FpSpec::ORDER>>;
};

/// The G_MULTIPLES of CurveAdx.
constexpr auto G_MULTIPLES_ADX =
    std::bit_cast<std::array<ecc::AffinePoint<CurveAdx>, G_MULTIPLES.size()>>(G_MULTIPLES);

/// The G_ENDO_MULTIPLES of CurveAdx.
constexpr auto G_ENDO_MULTIPLES_ADX =
    std::bit_cast<std::array<ecc::AffinePoint<CurveAdx>, G_MULTIPLES.size()>>(G_ENDO_MULTIPLES);
#endif

// The implementations of the public functions for the curve C: Curve or CurveAdx.

template <typename C>
std::optional<typename C::Fp> field_sqrt(const typename C::Fp& x) noexcept;

template <typename C>
std::optional<typename C::Fp> calculate_y(const typename C::Fp& x, bool y_parity) noexcept
{
    static constexpr typename C::Fp B{7};

    // Calculate y = √(x³ + 7).
    const auto xxx = sqr(x) * x;
    const auto opt_y = field_sqrt<C>(xxx + B);
    if (!opt_y.has_value())
        return std::nullopt;

    // Negate if different parity requested.
    const auto& y = *opt_y;
    const auto candidate_parity = (y.value() & 1) != 0;
    return (candidate_parity == y_parity) ? y : -y;
}

/// Recovers the public key on the curve C, given the odd multiples of G and their images under the
/// endomorphism on C.
template <typename C>
std::optional<AffinePoint> secp256k1_ecdsa_recover(
    const std::array<ecc::AffinePoint<C>, G_MULTIPLES.size()>& g_multiples,
    const std::array<ecc::AffinePoint<C>, G_MULTIPLES.size()>& g_endo_multiples,
    std::span<const uint8_t, 32> hash, std::span<const uint8_t, 32> r_bytes,
    std::span<const uint8_t, 32> s_bytes, bool parity, RecoveryMode mode) noexcept
{
    // Follows "Elliptic Curve Digital Signature Algorithm - Public key recovery"
    // https://en.wikipedia.org/wiki/Elliptic_Curve_Digital_Signature_Algorithm#Public_key_recovery

    // 1. Validate r and s are within [1, n-1].
    const auto opt_r = Curve::Fr::from_bytes(r_bytes);
    if (!opt_r.has_value() || *opt_r == 0) [[unlikely]]
        return std::nullopt;

    const auto opt_s = mode == RecoveryMode::strict ?
                           Curve::Fr::from_bytes<Curve::Fr::Range::half>(s_bytes) :
                           Curve::Fr::from_bytes<Curve::Fr::Range::full>(s_bytes);
    if (!opt_s.has_value() || *opt_s == 0) [[unlikely]]
        return std::nullopt;

    const auto& r = *opt_r;
    const auto& s = *opt_s;

    // 3. Hash of the message is already calculated in e.
    // 4. Convert hash e to z field element by doing z = e % n.
    //    https://www.rfc-editor.org/rfc/rfc6979#section-2.3.2
    //    Converting to Montgomery form performs the e % n reduction.
    const auto z = Curve::Fr{intx::be::unsafe::load<uint256>(hash.data())};

    // 5. Calculate u1 and u2.
    const auto r_inv = 1 / r;
    const auto u1 = -z * r_inv;
    const auto u2 = s * r_inv;
    assert(u2 != 0);  // Because s != 0 and r_inv != 0.

    // 2. Calculate y coordinate of R from r and v.
    const auto r_mont = typename C::Fp{r.value()};
    const auto y = calculate_y<C>(r_mont, parity);
    if (!y.has_value())
        return std::nullopt;

    // 6. Calculate public key point Q = u1×G + u2×R.
    const auto R = ecc::AffinePoint<C>{r_mont, *y};
    const auto Q = msm(u1.value(), g_multiples, g_endo_multiples, u2.value(), R);

    // The public key mustn't be the point at infinity. This check is cheaper on a non-affine point.
    if (Q == 0) [[unlikely]]
        return std::nullopt;

    return std::bit_cast<AffinePoint>(to_affine(Q));
}
}  // namespace

// FIXME: Change to "uncompress_point".
std::optional<Curve::Fp> calculate_y(const Curve::Fp& x, bool y_parity) noexcept
{
    return calculate_y<Curve>(x, y_parity);
}

evmc::address to_address(std::span<const uint8_t, 64> pubkey) noexcept
{
    const auto hashed = ethash::keccak256(pubkey.data(), pubkey.size());
    evmc::address ret;
    std::copy_n(&hashed.bytes[12], sizeof(ret), ret.bytes);
    return ret;
}

evmc::address to_address(const AffinePoint& pt) noexcept
{
    uint8_t serialized[64];
    pt.to_bytes(serialized);
    return to_address(serialized);
}

std::optional<AffinePoint> secp256k1_ecdsa_recover(std::span<const uint8_t, 32> hash,
    std::span<const uint8_t, 32> r_bytes, std::span<const uint8_t, 32> s_bytes, bool parity,
    RecoveryMode mode) noexcept
{
#ifdef __x86_64__
    if (cpu_has_adx)
        return secp256k1_ecdsa_recover(
            G_MULTIPLES_ADX, G_ENDO_MULTIPLES_ADX, hash, r_bytes, s_bytes, parity, mode);
#endif
    return secp256k1_ecdsa_recover(
        G_MULTIPLES, G_ENDO_MULTIPLES, hash, r_bytes, s_bytes, parity, mode);
}

std::optional<evmc::address> ecrecover(std::span<const uint8_t, 32> hash,
    std::span<const uint8_t, 32> r_bytes, std::span<const uint8_t, 32> s_bytes, bool parity,
    RecoveryMode mode) noexcept
{
    return secp256k1_ecdsa_recover(hash, r_bytes, s_bytes, parity, mode)
        .transform([](const auto& pubkey) { return to_address(pubkey); });
}

std::optional<Curve::Fp> field_sqrt(const Curve::Fp& x) noexcept
{
    return field_sqrt<Curve>(x);
}

namespace
{
template <typename C>
std::optional<typename C::Fp> field_sqrt(const typename C::Fp& x) noexcept
{
    // Computes modular exponentiation
    // x^0x3fffffffffffffffffffffffffffffffffffffffffffffffffffffffbfffff0c
    // Operations: 253 squares 13 multiplies
    // Main part generated by github.com/mmcloughlin/addchain v0.4.0.
    //   addchain search 0x3fffffffffffffffffffffffffffffffffffffffffffffffffffffffbfffff0c
    //     > secp256k1_sqrt.acc
    //   addchain gen -tmpl expmod.tmpl secp256k1_sqrt.acc
    //     > secp256k1_sqrt.cpp
    //
    // Exponentiation computation is derived from the addition chain:
    //
    // _10      = 2*1
    // _11      = 1 + _10
    // _1100    = _11 << 2
    // _1111    = _11 + _1100
    // _11110   = 2*_1111
    // _11111   = 1 + _11110
    // _1111100 = _11111 << 2
    // _1111111 = _11 + _1111100
    // x11      = _1111111 << 4 + _1111
    // x22      = x11 << 11 + x11
    // x27      = x22 << 5 + _11111
    // x54      = x27 << 27 + x27
    // x108     = x54 << 54 + x54
    // x216     = x108 << 108 + x108
    // x223     = x216 << 7 + _1111111
    // return     ((x223 << 23 + x22) << 6 + _11) << 2

    // Allocate Temporaries.
    typename C::Fp z;
    typename C::Fp t0;
    typename C::Fp t1;
    typename C::Fp t2;
    typename C::Fp t3;


    // Step 1: z = x^0x2
    z = sqr(x);

    // Step 2: z = x^0x3
    z = x * z;

    // Step 4: t0 = x^0xc
    t0 = sqr(z);
    for (int i = 1; i < 2; ++i)
        t0 = sqr(t0);

    // Step 5: t0 = x^0xf
    t0 = z * t0;

    // Step 6: t1 = x^0x1e
    t1 = sqr(t0);

    // Step 7: t2 = x^0x1f
    t2 = x * t1;

    // Step 9: t1 = x^0x7c
    t1 = sqr(t2);
    for (int i = 1; i < 2; ++i)
        t1 = sqr(t1);

    // Step 10: t1 = x^0x7f
    t1 = z * t1;

    // Step 14: t3 = x^0x7f0
    t3 = sqr(t1);
    for (int i = 1; i < 4; ++i)
        t3 = sqr(t3);

    // Step 15: t0 = x^0x7ff
    t0 = t0 * t3;

    // Step 26: t3 = x^0x3ff800
    t3 = sqr(t0);
    for (int i = 1; i < 11; ++i)
        t3 = sqr(t3);

    // Step 27: t0 = x^0x3fffff
    t0 = t0 * t3;

    // Step 32: t3 = x^0x7ffffe0
    t3 = sqr(t0);
    for (int i = 1; i < 5; ++i)
        t3 = sqr(t3);

    // Step 33: t2 = x^0x7ffffff
    t2 = t2 * t3;

    // Step 60: t3 = x^0x3ffffff8000000
    t3 = sqr(t2);
    for (int i = 1; i < 27; ++i)
        t3 = sqr(t3);

    // Step 61: t2 = x^0x3fffffffffffff
    t2 = t2 * t3;

    // Step 115: t3 = x^0xfffffffffffffc0000000000000
    t3 = sqr(t2);
    for (int i = 1; i < 54; ++i)
        t3 = sqr(t3);

    // Step 116: t2 = x^0xfffffffffffffffffffffffffff
    t2 = t2 * t3;

    // Step 224: t3 = x^0xfffffffffffffffffffffffffff000000000000000000000000000
    t3 = sqr(t2);
    for (int i = 1; i < 108; ++i)
        t3 = sqr(t3);

    // Step 225: t2 = x^0xffffffffffffffffffffffffffffffffffffffffffffffffffffff
    t2 = t2 * t3;

    // Step 232: t2 = x^0x7fffffffffffffffffffffffffffffffffffffffffffffffffffff80
    for (int i = 0; i < 7; ++i)
        t2 = sqr(t2);

    // Step 233: t1 = x^0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffff
    t1 = t1 * t2;

    // Step 256: t1 = x^0x3fffffffffffffffffffffffffffffffffffffffffffffffffffffff800000
    for (int i = 0; i < 23; ++i)
        t1 = sqr(t1);

    // Step 257: t0 = x^0x3fffffffffffffffffffffffffffffffffffffffffffffffffffffffbfffff
    t0 = t0 * t1;

    // Step 263: t0 = x^0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffefffffc0
    for (int i = 0; i < 6; ++i)
        t0 = sqr(t0);

    // Step 264: z = x^0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffefffffc3
    z = z * t0;

    // Step 266: z = x^0x3fffffffffffffffffffffffffffffffffffffffffffffffffffffffbfffff0c
    for (int i = 0; i < 2; ++i)
        z = sqr(z);

    if (sqr(z) != x)
        return std::nullopt;  // Computed value is not the square root.

    return z;
}
}  // namespace
}  // namespace evmone::crypto::secp256k1
