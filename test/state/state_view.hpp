// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2024 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "hash_utils.hpp"
#include <evmc/evmc.hpp>
#include <intx/intx.hpp>
#include <optional>

namespace evmone::state
{
using evmc::bytes;
using intx::uint256;

/// The hash of the empty code, i.e. keccak256({}).
constexpr auto EMPTY_CODE_HASH =
    0xc5d2460186f7233c927e7db2dcc703c0e500b653ca82273b7bfad8045d85a470_hash;

class StateView
{
public:
    struct Account
    {
        uint64_t nonce = 0;
        uint256 balance;
        Hash code_hash = EMPTY_CODE_HASH;
        bool has_storage = false;
    };

    virtual ~StateView() = default;
    virtual std::optional<Account> get_account(const Address& addr) const noexcept = 0;
    virtual bytes get_account_code(const Address& addr) const noexcept = 0;
    virtual Bytes32 get_storage(const Address& addr, const Bytes32& key) const noexcept = 0;
};


/// Interface to access hashes of known block headers.
class BlockHashes
{
public:
    virtual ~BlockHashes() = default;

    /// Returns the hash of the block header of the given block number.
    virtual Hash get_block_hash(int64_t block_number) const noexcept = 0;
};
}  // namespace evmone::state
