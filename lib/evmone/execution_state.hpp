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


/// The EVM memory.
///
/// The memory is a view of an allocation it doesn't own, but grows it with realloc(): the holder
/// takes back the data and capacity after the use.
class Memory
{
    /// The pointer to the allocation.
    // TODO: Use a dedicated byte type for the data, e.g. enum class Byte : uint8_t. Stores through
    // uint8_t or std::byte may alias any object, the memory size included; such stores cannot.
    uint8_t* m_data = nullptr;

    /// The "virtual" size of the memory.
    size_t m_size = 0;

    /// The size of allocated memory.
    size_t m_capacity = 0;

    /// Returns the pointer to the data at the offset, a multiple of 32, so aligned as the data.
    [[nodiscard, gnu::returns_nonnull]] uint8_t* aligned_at(size_t offset) noexcept
    {
        assert(offset % 32 == 0);
        assert(offset < m_capacity);
        return std::assume_aligned<alignof(std::max_align_t)>(&m_data[offset]);
    }

    /// grow() within the capacity.
    void grow_within_capacity(size_t new_size) noexcept
    {
        std::memset(aligned_at(m_size), 0, new_size - m_size);
        m_size = new_size;
    }

    /// grow() past the capacity. Out of line, so that the growths within the capacity pay nothing
    /// for the realloc() call.
    [[gnu::noinline]] void grow_capacity(size_t new_size) noexcept
    {
        m_capacity *= 2;  // Double the capacity.

        if (m_capacity < new_size)  // If not enough.
        {
            // Set capacity to required size rounded to multiple of page_size.
            m_capacity = ((new_size + (page_size - 1)) / page_size) * page_size;
        }

        m_data = reallocate(m_data, m_capacity);
        grow_within_capacity(new_size);
    }

public:
    /// The size of allocation "page".
    static constexpr size_t page_size = 4 * 1024;

    /// Reallocates the allocation at @p data, or allocates one if null, to @p capacity bytes.
    // TODO: Allocate the data aligned to 32 bytes, with allocate_at_least(), instead of realloc().
    [[nodiscard]] static uint8_t* reallocate(uint8_t* data, size_t capacity) noexcept
    {
        auto* const new_data = static_cast<uint8_t*>(std::realloc(data, capacity));
        abort_unless(new_data != nullptr, "out of memory");
        return new_data;
    }

    Memory(const Memory&) = delete;
    Memory& operator=(const Memory&) = delete;

    /// Creates the empty memory in the allocation at @p data of @p capacity bytes from
    /// reallocate(), which the growth past the capacity reallocates.
    Memory(uint8_t* data, size_t capacity) noexcept : m_data{data}, m_capacity{capacity}
    {
        assert(data != nullptr);
    }

    /// Returns the pointer to the allocation.
    [[nodiscard]] uint8_t* data() noexcept { return m_data; }

    uint8_t& operator[](size_t index) noexcept { return m_data[index]; }

    [[nodiscard]] size_t size() const noexcept { return m_size; }

    /// Returns the size of the allocated memory.
    [[nodiscard]] size_t capacity() const noexcept { return m_capacity; }

    /// Grows the memory to the given size. The extent is filled with zeros.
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

/// The EVM stack space and memory allocation of a call frame, which
/// VMContext::enter_call_frame() lends, and the transaction context cache.
struct CallFrameSpace
{
    uint256* stack_bottom = nullptr;
    uint8_t* memory_data = nullptr;
    size_t memory_capacity = 0;
    std::optional<evmc_tx_context>* tx_context = nullptr;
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

    /// The output of the last call or create.
    // The output stays valid until the next call (evmc_call_fn): calls and creates clear it
    // before they call the host.
    bytes_view return_data;
    size_t output_offset = 0;
    size_t output_size = 0;

private:
    /// The transaction context cache of the VM context.
    std::optional<evmc_tx_context>* m_tx_context = nullptr;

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
        memory{space.memory_data, space.memory_capacity},
        msg{&message},
        host{host_interface, host_ctx},
        rev{revision},
        m_tx_context{space.tx_context},
        state_gas{{.left = message.state_gas}},
        stack_bottom{space.stack_bottom}
    {}

    [[nodiscard]] bool in_static_mode() const { return (msg->flags & EVMC_STATIC) != 0; }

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
