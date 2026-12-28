// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2023 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "bn254.hpp"

namespace evmone::crypto::bn254
{
static_assert(AffinePoint{} == 0, "default constructed is the point at infinity");

bool validate(const AffinePoint& pt) noexcept
{
    const auto yy = pt.y * pt.y;
    const auto xxx = pt.x * pt.x * pt.x;
    const auto on_curve = yy == xxx + Curve::B;
    return on_curve || pt == 0;
}

AffinePoint mul(const AffinePoint& pt, const uint256& c) noexcept
{
    if (pt == 0)
        return pt;

    if (c == 0)
        return {};

    // Optimized using field endomorphism with scalar decomposition.
    // See ecc::decompose() for more details.
    const auto [k1, k2] = ecc::decompose<Curve>(c);

    const auto q = AffinePoint{Curve::BETA * pt.x, k2.sign ? -pt.y : pt.y};
    const auto p = AffinePoint{pt.x, k1.sign ? -pt.y : pt.y};
    const auto pr = msm(k1.value, p, k2.value, q);
    return ecc::to_affine(pr);
}

bool ecadd(std::span<uint8_t, 64> output, std::span<const uint8_t, 128> input) noexcept
{
    const auto p = AffinePoint::from_bytes(input.subspan<0, 64>());
    const auto q = AffinePoint::from_bytes(input.subspan<64, 64>());
    if (!p.has_value() || !q.has_value()) [[unlikely]]
        return false;
    if (!validate(*p) || !validate(*q)) [[unlikely]]
        return false;

    ecc::add_affine(*p, *q).to_bytes(output);
    return true;
}

bool ecmul(std::span<uint8_t, 64> output, std::span<const uint8_t, 96> input) noexcept
{
    const auto p = AffinePoint::from_bytes(input.subspan<0, 64>());
    if (!p.has_value() || !validate(*p)) [[unlikely]]
        return false;

    const auto c = be::load<uint256>(input.subspan<64, 32>());
    mul(*p, c).to_bytes(output);
    return true;
}

bool ecpairing(std::span<uint8_t, 32> output, std::span<const uint8_t> input) noexcept
{
    static constexpr size_t PAIR_SIZE = 192;
    if (input.size() % PAIR_SIZE != 0)
        return false;

    std::vector<std::pair<AffinePoint, ExtPoint>> pairs;
    pairs.reserve(input.size() / PAIR_SIZE);  // TODO: may throw std::bad_alloc.
    for (size_t i = 0; i != input.size(); i += PAIR_SIZE)
    {
        const auto pair = input.subspan(i).first<PAIR_SIZE>();
        const auto p = AffinePoint::from_bytes(pair.subspan<0, 64>());
        if (!p.has_value()) [[unlikely]]
            return false;

        // G2 EVM ABI feeds the imaginary coefficient before the real one for each Fq²,
        // so swap the offsets when reading into (real, imaginary) order.
        const auto qx_real = Fq::from_bytes(pair.subspan<96, 32>());
        const auto qx_imag = Fq::from_bytes(pair.subspan<64, 32>());
        const auto qy_real = Fq::from_bytes(pair.subspan<160, 32>());
        const auto qy_imag = Fq::from_bytes(pair.subspan<128, 32>());
        if (!qx_real || !qx_imag || !qy_real || !qy_imag) [[unlikely]]
            return false;
        const ExtPoint q{Fq2{*qx_real, *qx_imag}, Fq2{*qy_real, *qy_imag}};
        pairs.emplace_back(*p, q);
    }

    const auto res = pairing_check(pairs);
    if (!res.has_value())
        return false;

    be::store(output, uint256{*res ? 1 : 0});
    return true;
}
}  // namespace evmone::crypto::bn254
