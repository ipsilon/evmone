// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2019 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "bitset_span.hpp"
#include "fatal_error.hpp"
#include "state_gas.hpp"
#include <evmc/evmc.hpp>
#include <evmone/evmone.hpp>
#include <intx/intx.hpp>
#include <cassert>
#include <memory>
#include <string>
#include <vector>

namespace evmone
{
using evmc::bytes;
using evmc::bytes_view;
using intx::uint256;


/// The largest EVM memory of an execution the implementation can handle: 64 MiB.
/// The memory expansion to it costs over 8e9 gas.
constexpr size_t INTERNAL_MAX_MEMORY_SIZE = size_t{64} << 20;

/// The alignment of the call frames: of the EVM stack spaces and memories.
constexpr size_t CALL_FRAME_ALIGNMENT = 32;

/// The EVM memory, a view of the reservation the VM context lends for it, and the return data.
///
/// The reservation holds the largest memory and return data the execution can pay for together,
/// each up to INTERNAL_MAX_MEMORY_SIZE, so the memory never moves. The return data may lie in the
/// reservation, after the memory: the growth over it first moves it to the end of the reservation.
class Memory
{
    /// The memory data, aligned to CALL_FRAME_ALIGNMENT.
    // TODO: Use a dedicated byte type for the data, e.g. enum class Byte : uint8_t. Stores through
    // uint8_t or std::byte may alias any object, the memory size included; such stores cannot.
    uint8_t* m_data = nullptr;

    size_t m_size = 0;

    /// The size the memory grows to without moving the return data: the reservation, up to
    /// INTERNAL_MAX_MEMORY_SIZE, or less, up to the return data in it.
    size_t m_capacity = 0;

    /// The size of the reservation.
    size_t m_reservation = 0;

    /// The output of the last call or create. It stays valid until the next call (evmc_call_fn):
    /// calls and creates clear it before they call the host.
    bytes_view m_return_data;

    /// Returns the capacity with no return data in the reservation.
    [[nodiscard]] size_t max_capacity() const noexcept
    {
        return std::min(m_reservation, INTERNAL_MAX_MEMORY_SIZE);
    }

    /// Returns the pointer to the data at the offset, a multiple of CALL_FRAME_ALIGNMENT, so
    /// aligned as the data.
    [[nodiscard, gnu::returns_nonnull]] uint8_t* aligned_at(size_t offset) noexcept
    {
        assert(offset % CALL_FRAME_ALIGNMENT == 0);
        assert(offset < m_reservation);
        return std::assume_aligned<CALL_FRAME_ALIGNMENT>(&m_data[offset]);
    }

    /// grow() within the capacity.
    void grow_within_capacity(size_t new_size) noexcept
    {
        std::memset(aligned_at(m_size), 0, new_size - m_size);
        m_size = new_size;
    }

    /// grow() past the capacity. Out of line, so that the growths within the capacity pay nothing
    /// for moving the return data.
    [[gnu::noinline]] void grow_capacity(size_t new_size) noexcept
    {
        abort_unless(new_size <= INTERNAL_MAX_MEMORY_SIZE, "EVM memory above 64 MiB");

        if (m_capacity < max_capacity())
        {
            // The return data is in the way. At the end of the reservation, the memory the gas
            // pays for doesn't reach it.
            auto* const return_data = &m_data[m_reservation - m_return_data.size()];
            std::memmove(return_data, m_return_data.data(), m_return_data.size());
            m_return_data = {return_data, m_return_data.size()};
            m_capacity = std::min(m_reservation - m_return_data.size(), INTERNAL_MAX_MEMORY_SIZE);
        }
        assert(new_size <= m_capacity);
        grow_within_capacity(new_size);
    }

public:
    Memory(const Memory&) = delete;
    Memory& operator=(const Memory&) = delete;

    /// Creates the empty memory in the reservation at @p data of @p reservation bytes, a multiple
    /// of 32, aligned to CALL_FRAME_ALIGNMENT.
    Memory(uint8_t* data, size_t reservation) noexcept
      : m_data{data},
        m_capacity{std::min(reservation, INTERNAL_MAX_MEMORY_SIZE)},
        m_reservation{reservation}
    {
        assert(reinterpret_cast<uintptr_t>(data) % CALL_FRAME_ALIGNMENT == 0);
        assert(reservation % 32 == 0);
    }

    uint8_t& operator[](size_t index) noexcept { return m_data[index]; }

    [[nodiscard]] size_t size() const noexcept { return m_size; }

    /// Returns the size the memory grows to without moving the return data.
    [[nodiscard]] size_t capacity() const noexcept { return m_capacity; }

    /// Returns the pointer to the end of the memory.
    [[nodiscard]] uint8_t* end() noexcept { return &m_data[m_size]; }

    [[nodiscard]] bytes_view return_data() const noexcept { return m_return_data; }

    /// Sets the return data, which may lie in the reservation, after the memory.
    void set_return_data(bytes_view return_data) noexcept
    {
        m_return_data = return_data;
        m_capacity = max_capacity();
        if (!return_data.empty())
        {
            // The offset of the return data wraps around if the return data is before the memory.
            const auto offset = reinterpret_cast<uintptr_t>(return_data.data()) -
                                reinterpret_cast<uintptr_t>(m_data);
            m_capacity = std::min(m_capacity, size_t{offset});
        }
    }

    /// Grows the memory to the given size. The extent is filled with zeros.
    /// Aborts the process if the size exceeds INTERNAL_MAX_MEMORY_SIZE.
    ///
    /// @param new_size  New memory size. Must be larger than the current size and multiple of 32.
    void grow(size_t new_size) noexcept
    {
        // Restriction for future changes. EVM always has memory size as multiple of 32 bytes.
        INTX_REQUIRE(new_size % 32 == 0);

        // Allow only growing memory. Include hint for optimizing compiler.
        INTX_REQUIRE(new_size > m_size);

        if (new_size > m_capacity) [[unlikely]]
            grow_capacity(new_size);
        else
            grow_within_capacity(new_size);
    }
};

/// The EVM stack space and memory reservation of a call frame, which
/// VMContext::enter_call_frame() lends, and the transaction context cache.
struct CallFrameSpace
{
    uint256* stack_bottom = nullptr;
    uint8_t* memory_data = nullptr;
    size_t memory_reservation = 0;
    std::optional<evmc_tx_context>* tx_context = nullptr;

    /// Where the execution reports the end of its memory before a nested call.
    uint8_t** memory_end = nullptr;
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
    Revision rev = {};
    evmc_status_code status = EVMC_SUCCESS;

    size_t output_offset = 0;
    size_t output_size = 0;

private:
    /// The transaction context cache of the VM context.
    std::optional<evmc_tx_context>* m_tx_context = nullptr;

    /// Where the VM context reads the end of the memory for the call frame of a nested execution.
    uint8_t** m_memory_end = nullptr;

public:
    /// The frame's state-gas counters (EIP-8037).
    StateGas state_gas;

    /// The first slot of the EVM stack space of STACK_LIMIT items, the end of the empty stack.
    uint256* stack_bottom = nullptr;

    /// Creates the state for the execution of the message in the call frame's stack space and
    /// memory, with the transaction context cache.
    ExecutionState(const CallFrameSpace& space, const evmc_message& message, Revision revision,
        const evmc_host_interface& host_interface, evmc_host_context* host_ctx,
        bytes_view _code) noexcept
      : code{_code},
        memory{space.memory_data, space.memory_reservation},
        msg{&message},
        host{host_interface, host_ctx},
        rev{revision},
        m_tx_context{space.tx_context},
        m_memory_end{space.memory_end},
        state_gas{{.left = message.state_gas}},
        stack_bottom{space.stack_bottom}
    {}

    [[nodiscard]] bool in_static_mode() const { return (msg->flags & EVMC_STATIC) != 0; }

    /// Reports the end of the memory to the VM context before a nested call: the call frame of the
    /// nested execution starts there.
    void suspend_call_frame() noexcept { *m_memory_end = memory.end(); }

    /// Returns the transaction context, which the nested executions share, from the host at
    /// the first use.
    const evmc_tx_context& get_tx_context() noexcept
    {
        if (INTX_UNLIKELY(!m_tx_context->has_value()))
            m_tx_context->emplace(host.get_tx_context());
        return **m_tx_context;
    }
};

/// Builds the execution result for a finished frame from its final @p state and @p gas_left.
///
/// Applies the frame-exit rules shared by the baseline and advanced interpreters: an exceptional
/// halt consumes all gas (only a success or revert keeps it), the gas refund counts only on
/// success, and the output is the memory range recorded in the state. The output is not copied:
/// it stays valid until another execution with the VM context starts.
/// Requires @p gas_left + state.state_gas.spilled ≤ state.msg->gas.
inline evmc_result make_execution_result(ExecutionState& state, int64_t gas_left) noexcept
{
    assert(gas_left + state.state_gas.spilled <= state.msg->gas);

    if (state.rev >= Revision::AMSTERDAM && state.status != EVMC_SUCCESS)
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
    return {
        .status_code = state.status,
        .gas_left = gas_left,
        .gas_refund = gas_refund,
        .state_gas = state.state_gas,
        .output_data = state.output_size != 0 ? &state.memory[state.output_offset] : nullptr,
        .output_size = state.output_size,
    };
}
}  // namespace evmone
