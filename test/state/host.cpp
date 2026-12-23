// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2022 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "host.hpp"
#include "precompiles.hpp"
#include "system_contracts.hpp"
#include <evmone/constants.hpp>
#include <evmone/state_gas.hpp>
#include <evmone/vm.hpp>
#include <evmone/vm_context.hpp>

namespace evmone::state
{
bool Host::account_exists(const evmc::address& addr) const noexcept
{
    const auto& acc = m_state.get(to_address(addr));
    return !acc.nonexistent && (m_rev < Revision::SPURIOUS_DRAGON || !acc.is_empty());
}

evmc::bytes32 Host::get_storage(const evmc::address& addr, const evmc::bytes32& key) const noexcept
{
    return to_evmc_bytes32(m_state.get_storage(to_address(addr), to_bytes32(key)).current);
}

evmc_storage_status Host::set_storage(
    const evmc::address& addr, const evmc::bytes32& key, const evmc::bytes32& evmc_value) noexcept
{
    // Follow EVMC documentation https://evmc.ethereum.org/storagestatus.html#autotoc_md3
    // and EIP-2200 specification https://eips.ethereum.org/EIPS/eip-2200.

    assert(!m_state.get(to_address(addr)).nonexistent);
    const auto& value = to_bytes32(evmc_value);
    auto& storage_slot = m_state.get_storage(to_address(addr), to_bytes32(key));
    const auto& current = storage_slot.current;
    const auto& original = storage_slot.original;

    const auto dirty = original != current;
    const auto restored = original == value;
    const auto current_is_zero = current == Bytes32{};
    const auto value_is_zero = value == Bytes32{};

    auto status = EVMC_STORAGE_ASSIGNED;  // All other cases.
    if (!dirty && !restored)
    {
        if (current_is_zero)
            status = EVMC_STORAGE_ADDED;  // 0 → 0 → Z
        else if (value_is_zero)
            status = EVMC_STORAGE_DELETED;  // X → X → 0
        else
            status = EVMC_STORAGE_MODIFIED;  // X → X → Z
    }
    else if (dirty && !restored)
    {
        if (current_is_zero && !value_is_zero)
            status = EVMC_STORAGE_DELETED_ADDED;  // X → 0 → Z
        else if (!current_is_zero && value_is_zero)
            status = EVMC_STORAGE_MODIFIED_DELETED;  // X → Y → 0
    }
    else if (dirty)
    {
        assert(restored);  // Always true.
        if (current_is_zero)
            status = EVMC_STORAGE_DELETED_RESTORED;  // X → 0 → X
        else if (value_is_zero)
            status = EVMC_STORAGE_ADDED_DELETED;  // 0 → Y → 0
        else
            status = EVMC_STORAGE_MODIFIED_RESTORED;  // X → Y → X
    }

    m_state.journal_storage_change(storage_slot);
    storage_slot.current = value;  // Update current value.
    return status;
}

uint256be Host::get_balance(const evmc::address& addr) const noexcept
{
    return intx::be::store<uint256be>(m_state.get(to_address(addr)).balance);
}

uint64_t Host::get_nonce(const evmc::address& addr) const noexcept
{
    return m_state.get(to_address(addr)).nonce;
}

namespace
{
/// Check if an existing account is the "create collision"
/// as defined in the [EIP-7610](https://eips.ethereum.org/EIPS/eip-7610).
[[nodiscard]] bool is_create_collision(const Account& acc) noexcept
{
    // TODO: This requires much more testing:
    // - what if an account had storage but is destructed?
    // - what if an account had cold storage but it was emptied?
    // - what if an account without cold storage gain one?
    if (acc.nonce != 0)
        return true;
    if (acc.code_hash != Account::EMPTY_CODE_HASH)
        return true;
    if (acc.has_initial_storage)
        return true;

    // The hot storage is ignored because it can contain elements from access list.
    // TODO: Is this correct for destructed accounts?
    assert(!acc.destructed && "untested");
    return false;
}
}  // namespace

size_t Host::get_code_size(const evmc::address& addr) const noexcept
{
    const auto raw_code = m_state.get_code(to_address(addr));
    return raw_code.size();
}

evmc::bytes32 Host::get_code_hash(const evmc::address& addr) const noexcept
{
    const auto& acc = m_state.get(to_address(addr));
    if (acc.is_empty())
        return {};

    return to_evmc_bytes32(acc.code_hash);
}

size_t Host::copy_code(const evmc::address& addr, size_t code_offset, uint8_t* buffer_data,
    size_t buffer_size) const noexcept
{
    const auto code = m_state.get_code(to_address(addr));
    const auto code_slice = code.substr(std::min(code_offset, code.size()));
    const auto num_bytes = std::min(buffer_size, code_slice.size());
    std::copy_n(code_slice.begin(), num_bytes, buffer_data);
    return num_bytes;
}

bool Host::selfdestruct(const evmc::address& addr, const evmc::address& beneficiary) noexcept
{
    const auto& address = to_address(addr);
    const auto& beneficiary_address = to_address(beneficiary);
    auto& acc = m_state.get(address);
    assert(!acc.nonexistent);
    const auto balance = acc.balance;
    auto& beneficiary_acc = m_state.touch(beneficiary_address);

    m_state.journal_balance_change(beneficiary_acc);
    m_state.journal_balance_change(acc);

    if (m_rev >= Revision::CANCUN && !acc.just_created)
    {
        // EIP-6780:
        // "SELFDESTRUCT is executed in a transaction that is not the same
        // as the contract invoking SELFDESTRUCT was created"
        acc.balance = 0;
        beneficiary_acc.balance += balance;  // Keep balance if acc is the beneficiary.

        if (m_rev >= Revision::AMSTERDAM)
            emit_transfer_log(m_logs, address, beneficiary_address, balance);

        // Return "selfdestruct not registered".
        // In practice this affects only refunds before Cancun.
        return false;
    }

    if (m_rev < Revision::AMSTERDAM || beneficiary != addr)
    {
        // Transfer may happen multiple times per single account as account's balance
        // can be increased with a call following previous selfdestruct.
        beneficiary_acc.balance += balance;
        acc.balance = 0;  // Zero balance if acc is the beneficiary (before EIP-8246)
    }

    if (m_rev >= Revision::AMSTERDAM)
        emit_transfer_log(m_logs, address, beneficiary_address, balance);

    // Mark the destruction if not done already.
    if (!acc.destructed)
    {
        m_state.journal_account_flags(acc);
        acc.destructed = true;
        return true;
    }
    return false;
}

evmc::Result Host::create(const evmc_message& msg) noexcept
{
    assert(msg.kind == EVMC_CREATE || msg.kind == EVMC_CREATE2);
    assert(msg.recipient != evmc::address{});  // Must be computed already.

    const auto& recipient = to_address(msg.recipient);
    auto [new_acc, created] = m_state.get_or_create(recipient);
    if (!created)
    {
        // TODO: Add EVMC errors for creation failures.
        if (is_create_collision(new_acc))
            return evmc::Result{EVMC_FAILURE, {.left = msg.state_gas}};
        m_state.journal_create(new_acc);
    }

    assert(new_acc.nonce == 0);
    assert(!new_acc.just_created && !new_acc.code_changed);  // The create rollback clears them.

    if (m_rev >= Revision::SPURIOUS_DRAGON)
        new_acc.nonce = 1;  // No need to journal: create revert will 0 the nonce.

    new_acc.just_created = true;

    const auto& sender = to_address(msg.sender);
    auto& sender_acc = m_state.get(sender);  // TODO: Duplicated account lookup.
    assert(!sender_acc.nonexistent);
    const auto value = intx::be::load<intx::uint256>(msg.value);
    assert(sender_acc.balance >= value && "EVM must guarantee balance");
    m_state.journal_balance_change(sender_acc);
    m_state.journal_balance_change(new_acc);
    sender_acc.balance -= value;
    new_acc.balance += value;  // The new account may be prefunded.

    if (m_rev >= Revision::AMSTERDAM)
        emit_transfer_log(m_logs, sender, recipient, value);

    auto create_msg = msg;
    create_msg.input_data = nullptr;
    create_msg.input_size = 0;
    auto result =
        evmone::execute(m_vm, m_vm_ctx, *this, m_rev, create_msg, {msg.input_data, msg.input_size});
    if (result.status_code != EVMC_SUCCESS)
        return result;

    auto gas_left = result.gas_left;
    assert(gas_left >= 0);

    const bytes_view code{result.output_data, result.output_size};

    const size_t max_code_size =
        m_rev >= Revision::AMSTERDAM ? MAX_CODE_SIZE_AMSTERDAM : MAX_CODE_SIZE;
    if (m_rev >= Revision::SPURIOUS_DRAGON && code.size() > max_code_size)
        return evmc::Result{EVMC_FAILURE, {.left = msg.state_gas}};

    // Reject new contract code starting with the 0xEF byte (EIP-3541).
    if (m_rev >= Revision::LONDON && code.starts_with(0xEF))
        return evmc::Result{EVMC_CONTRACT_VALIDATION_FAILURE, {.left = msg.state_gas}};

    StateGas state_gas{result.state_gas};  // The initcode's state-gas for code deposit.
    if (m_rev >= Revision::AMSTERDAM)
    {
        // The code deposit splits into an execution-gas and a state-gas component (EIP-8037).
        const auto execution_cost = 6 * ((std::ssize(code) + 31) / 32);
        const auto state_cost = std::ssize(code) * COST_PER_STATE_BYTE;
        gas_left -= execution_cost;
        if (gas_left < 0 || !state_gas.charge(gas_left, state_cost))
            return evmc::Result{EVMC_FAILURE, {.left = msg.state_gas}};
        m_code_deposit_gas += state_cost;
    }
    else
    {
        // Code deployment cost.
        const auto cost = std::ssize(code) * 200;
        gas_left -= cost;
        if (gas_left < 0)
        {
            return (m_rev == Revision::FRONTIER) ?
                       evmc::Result{EVMC_SUCCESS, result.gas_left, result.gas_refund} :
                       evmc::Result{EVMC_FAILURE, {.left = msg.state_gas}};
        }
        m_code_deposit_gas += cost;
    }

    if (!code.empty())
    {
        new_acc.code_hash = keccak256(code);
        new_acc.code = code;
        new_acc.code_changed = true;
    }

    return evmc::Result{result.status_code, gas_left, result.gas_refund, state_gas};
}

evmc::Result Host::execute_message(const evmc_message& msg) noexcept
{
    if (msg.kind == EVMC_CREATE || msg.kind == EVMC_CREATE2)
        return create(msg);

    if (msg.kind == EVMC_CALL)
    {
        const auto& recipient = to_address(msg.recipient);
        const auto value = intx::be::load<intx::uint256>(msg.value);
        if (value == 0)
        {
            m_state.touch(recipient);
        }
        else
        {
            // We skip touching if we send value, because account cannot end up empty.
            // It will either have value, or code that transfers this value out, or will be
            // selfdestructed anyway.
            auto& recipient_acc = m_state.get_or_create(recipient).first;

            // Transfer value: sender → recipient.
            // The sender's balance is already checked therefore the sender account must exist.
            const auto& sender = to_address(msg.sender);
            auto& sender_acc = m_state.get(sender);
            assert(!sender_acc.nonexistent);
            assert(sender_acc.balance >= value);
            m_state.journal_balance_change(sender_acc);
            m_state.journal_balance_change(recipient_acc);
            sender_acc.balance -= value;
            recipient_acc.balance += value;

            if (m_rev >= Revision::AMSTERDAM)
                emit_transfer_log(m_logs, sender, recipient, value);
        }
    }

    // Calls to precompile address via EIP-7702 delegation execute empty code instead of precompile.
    const auto& code_address = to_address(msg.code_address);
    if ((msg.flags & EVMC_DELEGATED) == 0 && is_precompile(m_rev, code_address))
        return call_precompile(m_rev, msg, m_vm_ctx.precompile_output);

    // TODO: get_code() performs the account lookup. Add a way to get an account with code?
    const auto code = m_state.get_code(code_address);
    if (code.empty())  // Skip trivial execution.
        return evmc::Result{EVMC_SUCCESS, msg.gas, 0, {.left = msg.state_gas}};

    return evmone::execute(m_vm, m_vm_ctx, *this, m_rev, msg, code);
}

evmc::Result Host::call(const evmc_message& msg) noexcept
{
    if (msg.depth != 0 && (msg.kind == EVMC_CREATE || msg.kind == EVMC_CREATE2))
    {
        // Bump the creator's nonce (already done for depth 0). Not reverted if creation fails.
        auto& sender_acc = m_state.get(to_address(msg.sender));
        assert(!sender_acc.nonexistent);
        assert(sender_acc.nonce != MAX_NONCE);
        m_state.journal_bump_nonce(sender_acc);
        ++sender_acc.nonce;
    }

    const auto logs_checkpoint = m_logs.size();
    const auto state_checkpoint = m_state.checkpoint();
    const auto code_deposit_gas_checkpoint = m_code_deposit_gas;

    auto result = execute_message(msg);

    if (result.status_code != EVMC_SUCCESS)
    {
        assert(result.state_gas.left == msg.state_gas);
        assert(result.state_gas.spilled == 0);

        // The 0x03 (RIPEMD-160) touch quirk: a touch on this address is
        // never reverted. It only matters when the account is empty, so gate it by rev range.
        static constexpr auto ADDR_03 = 0x03_address;
        const bool is_03_touched = m_rev < Revision::PARIS && m_rev >= Revision::SPURIOUS_DRAGON &&
                                   m_state.get(ADDR_03).erase_if_empty;

        // Revert.
        m_state.rollback(state_checkpoint);
        m_logs.resize(logs_checkpoint);
        if (m_rev >= Revision::AMSTERDAM)  // The state-gas is returned (EIP-8037).
            m_code_deposit_gas = code_deposit_gas_checkpoint;

        if (is_03_touched) [[unlikely]]
            m_state.touch(ADDR_03);
    }
    return result;
}

evmc_tx_context Host::get_tx_context() const noexcept
{
    // TODO: The effective gas price is already computed in transaction validation.
    // TODO: The effective gas price calculation is broken for system calls (gas price 0).
    assert(m_tx.max_gas_price >= m_block.base_fee || m_tx.max_gas_price == 0);
    const auto priority_gas_price =
        std::min(m_tx.max_priority_gas_price, m_tx.max_gas_price - m_block.base_fee);
    const auto effective_gas_price = m_block.base_fee + priority_gas_price;

    return evmc_tx_context{
        .tx_gas_price = intx::be::store<uint256be>(effective_gas_price),  // By EIP-1559.
        .tx_origin = to_evmc_address(m_tx.sender),
        .block_coinbase = to_evmc_address(m_block.coinbase),
        .block_number = m_block.number,
        .block_timestamp = m_block.timestamp,
        .block_gas_limit = m_block.gas_limit,
        .block_prev_randao = to_evmc_bytes32(m_block.prev_randao),
        .chain_id = uint256be{m_block.chain_id},
        .block_base_fee = uint256be{m_block.base_fee},
        .blob_base_fee = intx::be::store<uint256be>(m_block.blob_base_fee.value_or(0)),
        // TODO: There are no evmc_bytes32 objects there, as for to_address().
        .blob_hashes = reinterpret_cast<const evmc_bytes32*>(m_tx.blob_hashes.data()),
        .blob_hashes_count = m_tx.blob_hashes.size(),
        .block_slot_number = m_block.slot_number.value_or(0),
    };
}

evmc::bytes32 Host::get_block_hash(int64_t block_number) const noexcept
{
    return to_evmc_bytes32(m_block_hashes.get_block_hash(block_number));
}

void Host::emit_log(const evmc::address& addr, const uint8_t* data, size_t data_size,
    const evmc::bytes32 topics[], size_t topics_count) noexcept
{
    // TODO: There are no Bytes32 objects there, as for to_address().
    assert(reinterpret_cast<uintptr_t>(topics) % alignof(Bytes32) == 0);
    const auto* const t = reinterpret_cast<const Bytes32*>(topics);
    m_logs.push_back({to_address(addr), {data, data_size}, {t, t + topics_count}});
}

evmc_access_status Host::access_account(const evmc::address& addr) noexcept
{
    if (m_rev < Revision::BERLIN)
        return EVMC_ACCESS_COLD;  // Ignore before Berlin.

    const auto& address = to_address(addr);
    if (is_precompile(m_rev, address))  // Precompiles are always warm. Don't insert to state.
        return EVMC_ACCESS_WARM;

    auto& acc = m_state.access(address);
    if (acc.access_status == EVMC_ACCESS_WARM)
        return EVMC_ACCESS_WARM;

    m_state.journal_account_flags(acc);
    acc.access_status = EVMC_ACCESS_WARM;
    return EVMC_ACCESS_COLD;
}

evmc_access_status Host::access_storage(
    const evmc::address& addr, const evmc::bytes32& key) noexcept
{
    auto& storage_slot = m_state.access_storage(to_address(addr), to_bytes32(key));
    if (storage_slot.access_status == EVMC_ACCESS_WARM)
        return EVMC_ACCESS_WARM;  // Nothing changes, skip journaling.
    m_state.journal_storage_change(storage_slot);
    storage_slot.access_status = EVMC_ACCESS_WARM;
    return EVMC_ACCESS_COLD;
}


evmc::bytes32 Host::get_transient_storage(
    const evmc::address& addr, const evmc::bytes32& key) const noexcept
{
    const auto& acc = m_state.get(to_address(addr));
    const auto it = acc.transient_storage.find(to_bytes32(key));
    return it != acc.transient_storage.end() ? to_evmc_bytes32(it->second) : evmc::bytes32{};
}

void Host::set_transient_storage(
    const evmc::address& addr, const evmc::bytes32& key, const evmc::bytes32& value) noexcept
{
    auto& acc = m_state.get(to_address(addr));
    assert(!acc.nonexistent);
    auto& slot = acc.transient_storage[to_bytes32(key)];
    m_state.journal_transient_storage_change(slot);
    slot = to_bytes32(value);
}
}  // namespace evmone::state
