// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2022 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <evmc/evmc.hpp>
#include <evmc/hex.hpp>
#include <evmone_precompiles/keccak.hpp>
#include <bit>
#include <span>

namespace evmone
{
using evmc::bytes;
using evmc::bytes_view;

namespace literals
{
/// Literal for Address. An invalid literal does not compile.
consteval Address operator""_address(const char* s)
{
    return evmc::from_hex<Address>(s).value();
}

/// Literal for Bytes32, padded with zeros on the left. An invalid literal does not compile.
consteval Bytes32 operator""_bytes32(const char* s)
{
    return evmc::from_hex<Bytes32>(s).value();
}

/// Literal for Hash, padded with zeros on the left. An invalid literal does not compile.
consteval Hash operator""_hash(const char* s)
{
    return evmc::from_hex<Hash>(s).value();
}
}  // namespace literals
using namespace literals;

/// The hash of the empty RLP list, i.e. keccak256({0xc0}).
static constexpr auto EmptyListHash =
    0x1dcc4de8dec75d7aab85b567b6ccd41ad312451b948a7413f0a142fd40d49347_hash;

/// Computes Keccak hash out of input bytes (wrapper of ethash::keccak256).
inline Hash keccak256(std::span<const uint8_t> data) noexcept
{
    return std::bit_cast<Hash>(ethash::keccak256(data.data(), data.size()));
}

/// Returns the address left-padded with zeros to 32 bytes.
inline Bytes32 pad_to_bytes32(const Address& addr) noexcept
{
    Bytes32 res;
    std::copy_n(addr.bytes, sizeof(addr), &res.bytes[sizeof(res) - sizeof(addr)]);
    return res;
}
}  // namespace evmone
