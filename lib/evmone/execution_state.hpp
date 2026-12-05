// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2019 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "bitset_span.hpp"
#include "fatal_error.hpp"
#include "state_gas.hpp"
#include <evmc/evmc.hpp>
#include <intx/intx.hpp>
#include <cassert>
#include <memory>
#include <string>
#include <vector>

#ifdef __SANITIZE_ADDRESS__
#define EVMONE_ASAN 1
#elifdef __has_feature
#if __has_feature(address_sanitizer)
#define EVMONE_ASAN 1
#endif
#endif

#ifdef EVMONE_ASAN
#include <sanitizer/asan_interface.h>
#endif

namespace evmone
{
using evmc::bytes;
using evmc::bytes_view;
using intx::uint256;


/// Marks the memory region as not addressable for AddressSanitizer.
inline void asan_poison([[maybe_unused]] const void* addr, [[maybe_unused]] size_t size) noexcept
{
#ifdef EVMONE_ASAN
    __asan_poison_memory_region(addr, size);
#endif
}

/// Marks the memory region as addressable for AddressSanitizer.
inline void asan_unpoison([[maybe_unused]] const void* addr, [[maybe_unused]] size_t size) noexcept
{
#ifdef EVMONE_ASAN
    __asan_unpoison_memory_region(addr, size);
#endif
}


/// The space of the EVM stack, a view of the space the VM context reserves for it.
class StackSpace
{
    uint256* m_bottom = nullptr;

public:
    /// The maximum number of EVM stack items.
    static constexpr auto limit = 1024;

    /// The size of the stack space in bytes.
    static constexpr auto SIZE = limit * sizeof(uint256);

    StackSpace() noexcept = default;

    /// Creates the view of the stack space at @p bottom, of SIZE bytes, aligned to 32 bytes.
    explicit StackSpace(uint256* bottom) noexcept : m_bottom{bottom} {}

    /// Returns the pointer to the first slot of the stack space, the end of the empty stack.
    [[nodiscard]] uint256* bottom() noexcept { return m_bottom; }
};


/// The largest EVM memory of an execution: 64 MiB. The memory expansion to it costs over 8e9 gas.
constexpr size_t MAX_MEMORY_SIZE = size_t{64} << 20;

/// The EVM memory, a view of the memory the VM context reserves for it.
///
/// The reservation holds the largest memory the execution can pay for, up to MAX_MEMORY_SIZE,
/// so the memory never moves.
class Memory
{
    /// The size of the AddressSanitizer red zone after the end of the memory.
    static constexpr size_t ASAN_REDZONE_SIZE = 32;

    /// The memory data, aligned to 32 bytes.
    // TODO: Use a dedicated byte type for the data, e.g. enum class Byte : uint8_t. Stores through
    // uint8_t or std::byte may alias any object, the memory size included; such stores cannot.
    uint8_t* m_data = nullptr;

    size_t m_size = 0;

    /// The size of the reservation.
    size_t m_capacity = 0;

    /// Returns the pointer to the data at the offset, a multiple of 32, so aligned as the data.
    [[nodiscard, gnu::returns_nonnull]] uint8_t* aligned_at(size_t offset) noexcept
    {
        assert(offset % 32 == 0);
        assert(offset < m_capacity);
        return std::assume_aligned<alignof(std::max_align_t)>(&m_data[offset]);
    }

    /// Poisons the red zone after the end of the memory, within the reservation.
    void poison_redzone() noexcept
    {
        asan_poison(&m_data[m_size], std::min(ASAN_REDZONE_SIZE, m_capacity - m_size));
    }

public:
    Memory() noexcept = default;
    Memory(const Memory&) = delete;
    Memory(Memory&&) noexcept = default;
    Memory& operator=(const Memory&) = delete;
    Memory& operator=(Memory&&) noexcept = default;

    /// Creates the empty memory in the reservation at @p data of @p capacity bytes.
    ///
    /// @param data      The reservation, aligned to 32 bytes.
    /// @param capacity  The size of the reservation, a multiple of 32.
    Memory(uint8_t* data, size_t capacity) noexcept : m_data{data}, m_capacity{capacity}
    {
        assert(reinterpret_cast<uintptr_t>(data) % 32 == 0);
        assert(capacity % 32 == 0);
        poison_redzone();
    }

    uint8_t& operator[](size_t index) noexcept { return m_data[index]; }

    [[nodiscard]] size_t size() const noexcept { return m_size; }

    /// Returns the size of the reservation.
    [[nodiscard]] size_t capacity() const noexcept { return m_capacity; }

    /// Returns the pointer to the end of the memory.
    [[nodiscard]] uint8_t* end() noexcept { return &m_data[m_size]; }

    /// Grows the memory to the given size. The extent is filled with zeros.
    /// Aborts the process if the size exceeds MAX_MEMORY_SIZE or the capacity.
    ///
    /// @param new_size  New memory size. Must be larger than the current size and a multiple of 32.
    void grow(size_t new_size) noexcept
    {
        // Restriction for future changes. EVM always has memory size as multiple of 32 bytes.
        INTX_REQUIRE(new_size % 32 == 0);

        // Allow only growing memory. Include hint for optimizing compiler.
        INTX_REQUIRE(new_size > m_size);

        abort_unless(new_size <= MAX_MEMORY_SIZE && new_size <= m_capacity,
            "EVM memory above 64 MiB or its reservation");

        asan_unpoison(&m_data[m_size], new_size - m_size);
        std::memset(aligned_at(m_size), 0, new_size - m_size);
        m_size = new_size;
        poison_redzone();
    }
};

/// Generic execution state for generic instructions implementations.
// NOLINTNEXTLINE(clang-analyzer-optin.performance.Padding)
class ExecutionState
{
public:
    /// The executed code, without the padding Baseline adds after it.
    bytes_view code;

    /// The bitset of the valid jump destinations in the code, set by Baseline's execute().
    BitsetSpan jumpdest_bitset{nullptr};

    int64_t gas_refund = 0;
    Memory memory;
    const evmc_message* msg = nullptr;
    evmc::HostContext host;
    evmc_revision rev = {};
    evmc_status_code status = EVMC_SUCCESS;
    bytes return_data;
    size_t output_offset = 0;
    size_t output_size = 0;

private:
    evmc_tx_context m_tx = {};

public:
    /// The frame's state-gas counters (EIP-8037).
    StateGas state_gas;

    StackSpace stack_space;

    ExecutionState() noexcept = default;

    ExecutionState(const evmc_message& message, evmc_revision revision,
        const evmc_host_interface& host_interface, evmc_host_context* host_ctx,
        bytes_view _code) noexcept
      : code{_code},
        msg{&message},
        host{host_interface, host_ctx},
        rev{revision},
        state_gas{{.left = message.state_gas}}
    {}

    /// Resets the state for a new execution, except the stack space and the memory:
    /// VMContext::acquire_execution_state() sets them.
    void reset(const evmc_message& message, evmc_revision revision,
        const evmc_host_interface& host_interface, evmc_host_context* host_ctx,
        bytes_view _code) noexcept
    {
        gas_refund = 0;
        state_gas = {{.left = message.state_gas}};
        msg = &message;
        host = {host_interface, host_ctx};
        rev = revision;
        return_data.clear();
        code = _code;
        status = EVMC_SUCCESS;
        output_offset = 0;
        output_size = 0;
        m_tx = {};
    }

    [[nodiscard]] bool in_static_mode() const { return (msg->flags & EVMC_STATIC) != 0; }

    const evmc_tx_context& get_tx_context() noexcept
    {
        if (INTX_UNLIKELY(m_tx.block_timestamp == 0))
            m_tx = host.get_tx_context();
        return m_tx;
    }
};

/// Builds the execution result for a finished frame from its final @p state and @p gas_left.
/// Requires @p gas_left + state.state_gas.spilled ≤ state.msg->gas.
///
/// Applies the frame-exit rules shared by the baseline and advanced interpreters: an exceptional
/// halt consumes all gas (only a success or revert keeps it), the gas refund counts only on
/// success, and the output is the memory range recorded in the state.
inline evmc_result make_execution_result(ExecutionState& state, int64_t gas_left) noexcept
{
    assert(gas_left + state.state_gas.spilled <= state.msg->gas);

    if (state.rev >= EVMC_AMSTERDAM && state.status != EVMC_SUCCESS)
    {
        // Unsuccessful frame doesn't commit any state changes, roll-back all state-gas costs.
        gas_left += state.state_gas.spilled;
        state.state_gas.left = state.msg->state_gas;
        state.state_gas.spilled = 0;
    }

    // An exceptional halt consumes all gas; only a success or revert keeps gas_left.
    if (state.status != EVMC_SUCCESS && state.status != EVMC_REVERT)
        gas_left = 0;
    const auto gas_refund = (state.status == EVMC_SUCCESS) ? state.gas_refund : 0;

    assert(state.output_size != 0 || state.output_offset == 0);
    return evmc::Result{state.status, gas_left, gas_refund,
        state.output_size != 0 ? &state.memory[state.output_offset] : nullptr, state.output_size,
        state.state_gas}
        .release_raw();
}
}  // namespace evmone
