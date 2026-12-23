// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2022 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "state.hpp"
#include "state_view.hpp"
#include <evmone/create_address.hpp>

namespace evmone::state
{
using evmc::uint256be;

class Host : public evmc::Host
{
    Revision m_rev;
    VM& m_vm;
    VMContext& m_vm_ctx;
    State& m_state;
    const BlockInfo& m_block;
    const BlockHashes& m_block_hashes;
    const Transaction& m_tx;
    std::vector<Log> m_logs;

    /// The gas charged for the code deposits, see TransactionReceipt::code_deposit_gas.
    int64_t m_code_deposit_gas = 0;

public:
    Host(Revision rev, VM& vm, VMContext& vm_ctx, State& state, const BlockInfo& block,
        const BlockHashes& block_hashes, const Transaction& tx) noexcept
      : m_rev{rev},
        m_vm{vm},
        m_vm_ctx{vm_ctx},
        m_state{state},
        m_block{block},
        m_block_hashes{block_hashes},
        m_tx{tx}
    {}

    [[nodiscard]] std::vector<Log>&& take_logs() noexcept { return std::move(m_logs); }

    [[nodiscard]] int64_t code_deposit_gas() const noexcept { return m_code_deposit_gas; }

    evmc::Result call(const evmc_message& msg) noexcept override;

    [[nodiscard]] bool account_exists(const evmc::address& addr) const noexcept override;

private:
    [[nodiscard]] evmc::bytes32 get_storage(
        const evmc::address& addr, const evmc::bytes32& key) const noexcept override;

    evmc_storage_status set_storage(const evmc::address& addr, const evmc::bytes32& key,
        const evmc::bytes32& value) noexcept override;

    [[nodiscard]] evmc::bytes32 get_transient_storage(
        const evmc::address& addr, const evmc::bytes32& key) const noexcept override;

    void set_transient_storage(const evmc::address& addr, const evmc::bytes32& key,
        const evmc::bytes32& value) noexcept override;

    [[nodiscard]] uint256be get_balance(const evmc::address& addr) const noexcept override;

    [[nodiscard]] uint64_t get_nonce(const evmc::address& addr) const noexcept override;

    [[nodiscard]] size_t get_code_size(const evmc::address& addr) const noexcept override;

    [[nodiscard]] evmc::bytes32 get_code_hash(const evmc::address& addr) const noexcept override;

    size_t copy_code(const evmc::address& addr, size_t code_offset, uint8_t* buffer_data,
        size_t buffer_size) const noexcept override;

    bool selfdestruct(
        const evmc::address& addr, const evmc::address& beneficiary) noexcept override;

    evmc::Result create(const evmc_message& msg) noexcept;

    [[nodiscard]] evmc_tx_context get_tx_context() const noexcept override;

    [[nodiscard]] evmc::bytes32 get_block_hash(int64_t block_number) const noexcept override;

    void emit_log(const evmc::address& addr, const uint8_t* data, size_t data_size,
        const evmc::bytes32 topics[], size_t topics_count) noexcept override;

public:
    evmc_access_status access_account(const evmc::address& addr) noexcept override;

private:
    evmc_access_status access_storage(
        const evmc::address& addr, const evmc::bytes32& key) noexcept override;

    evmc::Result execute_message(const evmc_message& msg) noexcept;
};
}  // namespace evmone::state
