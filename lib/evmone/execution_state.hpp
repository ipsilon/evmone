// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2019 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "bitset_span.hpp"
#include "constants.hpp"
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


/// The alignment of the call frames: of the EVM stack spaces and memories.
constexpr auto CALL_FRAME_ALIGNMENT = sizeof(uint256);

/// The EVM memory, a view of the reservation the VM context lends for it, and the return data.
///
/// The memory never moves. The return data may lie in the reservation, after the memory: the
/// growth over it first moves it to the end of the reservation.
class Memory
{
    /// The memory data, aligned to CALL_FRAME_ALIGNMENT.
    // TODO: Use a dedicated byte type for the data, e.g. enum class Byte : uint8_t. Stores through
    // uint8_t or std::byte may alias any object, the memory size included; such stores cannot.
    uint8_t* m_data = nullptr;

    size_t m_size = 0;

    /// The size the memory grows to without moving the return data: the reservation, or less,
    /// up to the return data in it.
    size_t m_capacity = 0;

    /// The size of the reservation.
    size_t m_reservation = 0;

    /// The output of the last call or create. It stays valid until the next call (evmc_call_fn).
    // Calls and creates clear it before they call the host.
    bytes_view m_return_data;

    /// Returns the pointer to the data at the offset, a multiple of CALL_FRAME_ALIGNMENT, so
    /// aligned as the data.
    [[nodiscard, gnu::returns_nonnull]] uint8_t* aligned_at(size_t offset) noexcept
    {
        assert(offset % CALL_FRAME_ALIGNMENT == 0);
        assert(offset < m_capacity);
        return std::assume_aligned<CALL_FRAME_ALIGNMENT>(&m_data[offset]);
    }

    /// grow() within the capacity.
    void grow_within_capacity(size_t new_size) noexcept
    {
        std::memset(aligned_at(m_size), 0, new_size - m_size);
        m_size = new_size;
    }

    /// grow() past the capacity: moves the return data to the end of the reservation if it is in
    /// the way. Aborts the process if the memory still doesn't fit.
    [[gnu::noinline]] void grow_capacity(size_t new_size) noexcept
    {
        if (m_capacity < m_reservation)
        {
            m_capacity = m_reservation - m_return_data.size();
            auto* const return_data = &m_data[m_capacity];
            std::memmove(return_data, m_return_data.data(), m_return_data.size());
            m_return_data = {return_data, m_return_data.size()};
        }
        abort_unless(new_size <= m_capacity, "EVM memory too large");
        grow_within_capacity(new_size);
    }

public:
    Memory(const Memory&) = delete;
    Memory& operator=(const Memory&) = delete;

    /// Creates the empty memory in the reservation at @p data of @p reservation bytes, a multiple
    /// of 32, aligned to CALL_FRAME_ALIGNMENT.
    Memory(uint8_t* data, size_t reservation) noexcept
      : m_data{data}, m_capacity{reservation}, m_reservation{reservation}
    {
        assert(reinterpret_cast<uintptr_t>(data) % CALL_FRAME_ALIGNMENT == 0);
        assert(reservation % 32 == 0);
    }

    uint8_t& operator[](size_t index) noexcept { return m_data[index]; }

    [[nodiscard]] size_t size() const noexcept { return m_size; }

    /// Returns the size the memory grows to without moving the return data.
    [[nodiscard]] size_t capacity() const noexcept { return m_capacity; }

    /// Returns the pointer to the end of the memory.
    [[nodiscard]] uint8_t* end() const noexcept { return &m_data[m_size]; }

    /// Returns the size of the rest of the reservation, after the memory.
    [[nodiscard]] size_t rest_size() const noexcept { return m_reservation - m_size; }

    [[nodiscard]] bytes_view return_data() const noexcept { return m_return_data; }

    /// Sets the return data. If not empty, it may lie in the reservation, after the memory.
    void set_return_data(bytes_view return_data) noexcept
    {
        m_return_data = return_data;
        m_capacity = m_reservation;
        if (return_data.empty())  // The pointer may be anything.
            return;

        // The return data may be in another allocation: std::less orders also such pointers.
        const auto* const begin = return_data.data();
        if (!std::less{}(begin, m_data) && std::less{}(begin, m_data + m_reservation))
        {
            m_capacity = static_cast<size_t>(begin - m_data);
            assert(m_size <= m_capacity);
            assert(return_data.size() <= m_reservation - m_capacity);
        }
    }

    /// Grows the memory to the given size. The extent is filled with zeros.
    /// Aborts the process if it doesn't fit in the reservation together with the return data there.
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

/// The call frame of an execution in the VM context: its EVM stack space and memory reservation,
/// and the links to the VM context: the transaction context cache and the innermost memory.
///
/// Created by VMContext::enter_call_frame(). The destruction leaves the call frame, which must be
/// the innermost one. The memory, with the output of the execution, stays valid until a call frame
/// is entered or the memory of the caller grows.
class CallFrameSpace
{
    /// The memory of the call frame this one is nested in, or the root memory.
    const Memory& m_caller_memory;

public:
    uint256* const stack_bottom;

    /// The size of the memory reservation, which follows the STACK_LIMIT items of the stack space.
    const size_t memory_reservation;
    std::optional<evmc_tx_context>& tx_context;

private:
    /// The VM context's pointer to the innermost memory.
    const Memory*& m_innermost_memory;

public:
    CallFrameSpace(uint256* stack, size_t reservation, std::optional<evmc_tx_context>& tx,
        const Memory*& innermost) noexcept
      : m_caller_memory{*innermost},
        stack_bottom{stack},
        memory_reservation{reservation},
        tx_context{tx},
        m_innermost_memory{innermost}
    {}

    CallFrameSpace(const CallFrameSpace&) = delete;
    CallFrameSpace& operator=(const CallFrameSpace&) = delete;
    ~CallFrameSpace() noexcept { m_innermost_memory = &m_caller_memory; }

    /// Registers the memory created in the reservation as the innermost one until the call frame
    /// is left: the VM context places the call frame of a nested execution after it.
    void register_memory(const Memory& memory) const noexcept
    {
        assert(m_innermost_memory == &m_caller_memory);
        m_innermost_memory = &memory;
    }

    /// Returns the beginning of the memory reservation.
    [[nodiscard]] uint8_t* memory_data() const noexcept
    {
        return reinterpret_cast<uint8_t*>(stack_bottom + STACK_LIMIT);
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
    Revision rev = {};
    evmc_status_code status = EVMC_SUCCESS;

    size_t output_offset = 0;
    size_t output_size = 0;

private:
    /// The transaction context cache of the VM context.
    std::optional<evmc_tx_context>& m_tx_context;

public:
    /// The frame's state-gas counters (EIP-8037).
    StateGas state_gas;

    /// The first slot of the EVM stack space of STACK_LIMIT items, the end of the empty stack.
    uint256* stack_bottom = nullptr;

    /// Creates the state for the execution of the message in the call frame's stack space and
    /// memory, with the transaction context cache. Registers the memory in the VM context, which
    /// refers to it until the call frame is left.
    ExecutionState(const CallFrameSpace& space, const evmc_message& message, Revision revision,
        const evmc_host_interface& host_interface, evmc_host_context* host_ctx,
        bytes_view _code) noexcept
      : code{_code},
        memory{space.memory_data(), space.memory_reservation},
        msg{&message},
        host{host_interface, host_ctx},
        rev{revision},
        m_tx_context{space.tx_context},
        state_gas{{.left = message.state_gas}},
        stack_bottom{space.stack_bottom}
    {
        space.register_memory(memory);
    }

    [[nodiscard]] bool in_static_mode() const { return (msg->flags & EVMC_STATIC) != 0; }

    /// Returns the transaction context, which the nested executions share, from the host at
    /// the first use.
    const evmc_tx_context& get_tx_context() noexcept
    {
        if (INTX_UNLIKELY(!m_tx_context.has_value()))
            m_tx_context.emplace(host.get_tx_context());
        return *m_tx_context;
    }
};

/// Builds the execution result for a finished frame from its final @p state and @p gas_left.
///
/// Applies the frame-exit rules shared by the baseline and advanced interpreters: an exceptional
/// halt consumes all gas (only a success or revert keeps it), the gas refund counts only on
/// success, and the output is the memory range recorded in the state. The output is not copied:
/// it stays valid until another execution with the VM context starts or the memory of the caller
/// grows.
inline evmc_result make_execution_result(ExecutionState& state, int64_t gas_left) noexcept
{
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
