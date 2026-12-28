// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2023 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ecc.hpp"
#include "hash_types.h"
#include <evmone/common.hpp>
#include <optional>

namespace evmone::crypto::secp256k1
{
using namespace intx;

struct Curve
{
    using uint_type = uint256;

    struct FpSpec
    {
        /// The field prime number (P).
        static constexpr auto ORDER =
            0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffefffffc2f_u256;
    };
    using Fp = ecc::FieldElement<FpSpec>;

    struct FrSpec
    {
        /// The secp256k1 curve group order (N).
        static constexpr auto ORDER =
            0xfffffffffffffffffffffffffffffffebaaedce6af48a03bbfd25e8cd0364141_u256;
    };
    using Fr = ecc::FieldElement<FrSpec>;

    static constexpr auto& FIELD_PRIME = Fp::ORDER;
    static constexpr auto& ORDER = Fr::ORDER;

    static constexpr auto A = 0;
};

using AffinePoint = ecc::AffinePoint<Curve>;

/// Square root for secp256k1 prime field.
///
/// Computes √x mod P by computing modular exponentiation x^((P+1)/4),
/// where P is ::FieldPrime.
///
/// @return Square root of x if it exists, std::nullopt otherwise.
std::optional<Curve::Fp> field_sqrt(const Curve::Fp& x) noexcept;

/// Calculate y coordinate of a point having x coordinate and y parity.
std::optional<Curve::Fp> calculate_y(const Curve::Fp& x, bool y_parity) noexcept;

/// Hash the secp256k1 uncompressed public key to Ethereum address.
Address to_address(std::span<const uint8_t, 64> pubkey) noexcept;

/// Convert the secp256k1 point (uncompressed public key) to Ethereum address.
Address to_address(const AffinePoint& pt) noexcept;

/// Computes the Ethereum address of the secret key, which must be in [1, Curve::ORDER).
///
/// Not constant-time: use only for public test keys, never for real secrets.
Address secret_key_to_address(const uint256& secret_key) noexcept;

/// The strictness of the signer recovery from a signature.
enum class RecoveryMode : bool
{
    strict,     ///< Restrict s value range to lower half, prevents signature malleability (EIP-2).
    malleable,  ///< Full range for s value, signature is malleable.
};

std::optional<AffinePoint> secp256k1_ecdsa_recover(std::span<const uint8_t, 32> hash,
    std::span<const uint8_t, 32> r_bytes, std::span<const uint8_t, 32> s_bytes, bool parity,
    RecoveryMode mode) noexcept;

/// Recovers the address that signed the message @p hash.
///
/// TODO: Make strict mode the default.
std::optional<Address> ecrecover(std::span<const uint8_t, 32> hash,
    std::span<const uint8_t, 32> r_bytes, std::span<const uint8_t, 32> s_bytes, bool parity,
    RecoveryMode mode = RecoveryMode::malleable) noexcept;

}  // namespace evmone::crypto::secp256k1
