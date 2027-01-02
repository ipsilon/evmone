// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "sign.hpp"
#include "rlp.hpp"
#include "rlp_encode.hpp"
#include <evmone_precompiles/secp256k1.hpp>

namespace evmone::test
{
using namespace intx::literals;

namespace
{
struct Signature
{
    intx::uint256 r;
    intx::uint256 s;
    uint8_t y_parity = 0;
};

/// Computes the ECDSA signature of the message @p hash with s in the lower half of the range
/// (EIP-2).
///
/// SEC 1: Elliptic Curve Cryptography, version 2.0, section 4.1.3.
Signature sign(const Hash& hash, const Bytes32& secret_key) noexcept
{
    using Fr = crypto::secp256k1::Curve::Fr;

    // The ephemeral key k is always 1 instead of random. This makes the point R = k×G
    // the generator G, so r is the x coordinate of G and s = k⁻¹(e + r×d) needs no inversion.
    static constexpr auto G_X =
        0x79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798_u256;

    const auto e = Fr{intx::be::load<intx::uint256>(hash)};
    const auto d = Fr{intx::be::load<intx::uint256>(secret_key)};
    const auto s = e + Fr{G_X} * d;

    // The y coordinate of G is even. Negating s negates R and flips the parity.
    const auto negate = s.value() > Fr::ORDER / 2;
    return {.r = G_X, .s = (negate ? -s : s).value(), .y_parity = uint8_t{negate}};
}
}  // namespace

void sign_transaction(state::Transaction& tx, const Bytes32& secret_key) noexcept
{
    const auto h = state::compute_transaction_signing_hash(tx, rlp::encode(tx));
    const auto [r, s, y_parity] = sign(h, secret_key);

    uint64_t v_base = 0;
    if (tx.type == state::Transaction::Type::legacy)
    {
        const auto is_protected = tx.chain_id_protected();
        assert(!is_protected || tx.chain_id <= (std::numeric_limits<uint64_t>::max() - 36) / 2);
        v_base = is_protected ? 35 + 2 * tx.chain_id : 27;  // (EIP-155)
    }

    tx.v = v_base + y_parity;
    tx.r = r;
    tx.s = s;
}

void sign_authorization(state::Authorization& auth, const Bytes32& secret_key) noexcept
{
    const auto h = state::compute_authorization_signing_hash(auth);
    const auto [r, s, y_parity] = sign(h, secret_key);
    auth.y_parity = y_parity;
    auth.r = r;
    auth.s = s;
}
}  // namespace evmone::test
