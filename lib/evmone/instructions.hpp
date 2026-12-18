// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2019 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "constants.hpp"
#include "execution_state.hpp"
#include "instructions_traits.hpp"
#include "instructions_xmacro.hpp"
#include <evmone_precompiles/keccak.hpp>

namespace evmone
{
using code_iterator = const uint8_t*;

/// Represents the pointer to the stack top item
/// and allows retrieving stack items and manipulating the pointer.
class StackTop
{
    uint256* m_end;  ///< Pointer to the stack end (1 slot above the stack top item).

public:
    explicit(false) StackTop(uint256* end) noexcept
      : m_end{std::assume_aligned<sizeof(uint256)>(end)}
    {}

    /// Returns the pointer to the stack end (the stack slot above the top item).
    [[nodiscard]] uint256* end() noexcept { return m_end; }

    /// Returns the reference to the stack item by index, where 0 means the top item
    /// and positive index values the items further down the stack.
    /// Using [-1] is also valid, but .push() should be used instead.
    [[nodiscard]] uint256& operator[](int index) noexcept { return m_end[-1 - index]; }

    /// Returns the reference to the stack top item.
    [[nodiscard]] uint256& top() noexcept { return m_end[-1]; }

    /// Returns the current top item and move the stack top pointer down.
    /// The value is returned by reference because the stack slot remains valid.
    [[nodiscard]] uint256& pop() noexcept { return *--m_end; }

    /// Assigns the value to the stack top and moves the stack top pointer up.
    void push(const uint256& value) noexcept { *m_end++ = value; }

    /// Assigns the 64-bit value to the stack top and moves the stack top pointer up.
    void push(uint64_t value) noexcept { *m_end++ = value; }
};


/// Instruction execution result.
struct Result
{
    evmc_status_code status;
    int64_t gas_left;
};

/// Instruction result indicating that execution terminates unconditionally.
struct TermResult : Result
{};


/// Swap two values.
constexpr void fast_swap(uint256& x, uint256& y) noexcept
{
    // The simple std::swap(stack.top(), stack[N]) is not used to work around
    // clang missed optimization: https://github.com/llvm/llvm-project/issues/59116
    // TODO(clang): Check if #59116 bug fix has been released.

    const auto t0 = x[0];
    const auto t1 = x[1];
    const auto t2 = x[2];
    const auto t3 = x[3];
    x = y;
    y[0] = t0;
    y[1] = t1;
    y[2] = t2;
    y[3] = t3;
}

/// Decode DUPN/SWAPN immediate. Returns the stack depth n [17–235],
/// or std::nullopt if the immediate is in the forbidden range [0x5b–0x7f].
constexpr std::optional<int> decode_dupn_swapn_imm(uint8_t imm) noexcept
{
    if (imm >= 0x5b && imm <= 0x7f)
        return std::nullopt;
    return static_cast<uint8_t>(imm + 0x91);
}

/// Decode EXCHANGE immediate. Returns the pair (n, m) with 1 <= n < m and n + m <= 30,
/// or std::nullopt if the immediate is in the forbidden range [0x52–0x7f].
constexpr std::optional<std::pair<int, int>> decode_exchange_imm(uint8_t imm) noexcept
{
    if (imm >= 0x52 && imm <= 0x7f)
        return std::nullopt;
    const auto k = imm ^ 0x8f;
    const auto q = k / 16;
    const auto r = k % 16;
    return (q < r) ? std::pair{q + 1, r + 1} : std::pair{r + 1, 29 - q};
}

constexpr auto max_buffer_size = std::numeric_limits<uint32_t>::max();

/// The size of the EVM 256-bit word.
constexpr auto word_size = 32;

/// Returns number of words what would fit to provided number of bytes,
/// i.e. it rounds up the number bytes to number of words.
constexpr int64_t num_words(uint64_t size_in_bytes) noexcept
{
    return static_cast<int64_t>((size_in_bytes + (word_size - 1)) / word_size);
}

/// Computes gas cost of copying the given amount of bytes to/from EVM memory.
constexpr int64_t copy_cost(uint64_t size_in_bytes) noexcept
{
    constexpr auto WordCopyCost = 3;
    return num_words(size_in_bytes) * WordCopyCost;
}

/// The gas cost of growing the memory of the given size in bytes by one word.
///
/// From n to n + 1 words the memory cost grows by 3 + (n + 1)^2 / 512 - n^2 / 512.
/// With n^2 = 512q + r, (n + 1)^2 = 512q + r + 2n + 1, so the growth is
/// (r + 2n + 1 + 3 * 512) / 512. Only r = n^2 % 512 is needed, so n^2 may wrap around
/// and 32-bit arithmetic is exact: offsets and sizes are limited to 32 bits, so the
/// memory has at most 2^28 words.
constexpr int64_t memory_word_growth_cost(size_t size) noexcept
{
    const auto n = static_cast<uint32_t>(size / word_size);
    return int64_t{(n * n % 512 + 2 * n + 1 + 3 * 512) / 512};
}

/// The gas cost of growing the memory from the size to new_size bytes.
constexpr int64_t memory_growth_cost(size_t size, uint64_t new_size) noexcept
{
    const auto new_words = num_words(new_size);
    const auto current_words = static_cast<int64_t>(size / word_size);
    const auto new_cost = 3 * new_words + new_words * new_words / 512;
    const auto current_cost = 3 * current_words + current_words * current_words / 512;
    return new_cost - current_cost;
}

/// Grows EVM memory and checks its cost: any growth, the general case of grow_memory().
[[gnu::noinline]] inline int64_t grow_memory_general(
    int64_t gas_left, Memory& memory, uint64_t new_size) noexcept
{
    // This implementation recomputes memory.size(). This value is already known to the caller
    // and can be passed as a parameter, but this makes no difference to the performance.
    gas_left -= memory_growth_cost(memory.size(), new_size);
    // TODO: With 32-bit size_t, a new size of 2^32 bytes or more wraps around here and the memory
    // access goes out of bounds. This needs about 3.5e13 gas, far above real gas limits.
    if (gas_left >= 0) [[likely]]
        memory.grow(static_cast<size_t>(num_words(new_size) * word_size));
    return gas_left;
}

/// grow_memory_general() for a copy to [offset, new_size), which overwrites it right after.
/// It zeroes only the words the copy does not cover whole, and the last word in any case.
[[gnu::noinline]] inline int64_t grow_memory_general_for_copy(
    Memory& memory, uint64_t new_size, uint64_t offset, int64_t gas_left) noexcept
{
    gas_left -= memory_growth_cost(memory.size(), new_size);
    if (gas_left >= 0) [[likely]]
    {
        const auto end = static_cast<size_t>(num_words(new_size) * word_size);
        memory.grow(end, static_cast<size_t>(num_words(offset) * word_size), end - word_size);
    }
    return gas_left;
}

/// Grows EVM memory and checks its cost.
///
/// This function should not be inlined because this may affect other inlining decisions:
/// - making check_memory() too costly to inline,
/// - making mload()/mstore()/mstore8() too costly to inline.
///
/// The most common growth, by one word within the capacity, is made here. Any other goes to
/// grow_memory_general(), out of line, so that this function saves no callee-saved registers.
///
/// @param new_size  The memory size needed, larger than the current one.
///
/// TODO: This function should be moved to Memory class.
[[gnu::noinline]] inline int64_t grow_memory(
    int64_t gas_left, Memory& memory, uint64_t new_size) noexcept
{
    const auto size = memory.size();
    assert(new_size > size);
    if (new_size <= size + word_size && size + word_size <= memory.capacity()) [[likely]]
    {
        gas_left -= memory_word_growth_cost(size);
        if (gas_left >= 0) [[likely]]
            memory.grow(size + word_size);
        return gas_left;
    }
    return grow_memory_general(gas_left, memory, new_size);
}

/// grow_memory() for an MSTORE, which overwrites the 32 bytes up to new_size right after:
/// when they are the new word, the word is left unzeroed. A store straddling the memory end and
/// one starting at it take separate paths, so that the straddling one tests new_size only once,
/// as in grow_memory().
[[gnu::noinline]] inline int64_t grow_memory_for_store(
    int64_t gas_left, Memory& memory, uint64_t new_size) noexcept
{
    const auto size = memory.size();
    const auto end = size + word_size;
    assert(new_size > size);
    if (new_size < end)  // The store straddles the memory end.
    {
        if (end <= memory.capacity()) [[likely]]
        {
            gas_left -= memory_word_growth_cost(size);
            if (gas_left >= 0) [[likely]]
                memory.grow(end);
            return gas_left;
        }
    }
    else if (new_size == end)  // The store starts at the memory end.
    {
        if (end <= memory.capacity()) [[likely]]
        {
            gas_left -= memory_word_growth_cost(size);
            if (gas_left >= 0) [[likely]]
                memory.grow(end, end - word_size, end);
            return gas_left;
        }
    }
    return grow_memory_general(gas_left, memory, new_size);
}

/// grow_memory() for a copy to [offset, new_size), which overwrites it right after.
/// A growth by one word is zeroed whole, any other goes to grow_memory_general_for_copy().
///
/// gas_left goes last: as the first argument, it costs GCC an instruction in the out-of-line
/// returndatacopy().
[[gnu::noinline]] inline int64_t grow_memory_for_copy(
    Memory& memory, uint64_t new_size, uint64_t offset, int64_t gas_left) noexcept
{
    const auto size = memory.size();
    const auto end = size + word_size;
    assert(new_size > size);
    if (new_size > end || end > memory.capacity()) [[unlikely]]
        return grow_memory_general_for_copy(memory, new_size, offset, gas_left);
    gas_left -= memory_word_growth_cost(size);
    if (gas_left >= 0) [[likely]]
        memory.grow(end);
    return gas_left;
}

/// How an instruction overwrites the memory it checks, right after the check grows it.
/// The growth may leave unzeroed the new words the instruction overwrites whole. An instruction
/// that fails before writing them ends the execution, whose memory is not read again.
enum class MemoryOverwrite
{
    none,   ///< Any other: the reads, MSTORE8, MCOPY (its source may lie in the new memory), the
            ///< calls, etc.
    store,  ///< MSTORE: the 32 bytes at the offset.
    copy,   ///< CALLDATACOPY, CODECOPY, EXTCODECOPY and RETURNDATACOPY: all the bytes, with
            ///< zeros past the end of the source.
};

/// Check memory requirements of a reasonable size.
///
/// @tparam Overwrite  How the instruction overwrites the memory it checks, see MemoryOverwrite.
template <MemoryOverwrite Overwrite = MemoryOverwrite::none>
inline bool check_memory(
    int64_t& gas_left, Memory& memory, const uint256& offset, uint64_t size) noexcept
{
    // Not offset > max_buffer_size: the branch-free intx comparison takes more instructions
    // with GCC, and this check almost never fails, so its branches are predicted.
    if (((offset[3] | offset[2] | offset[1]) != 0) || (offset[0] > max_buffer_size))
        return false;

    const auto new_size = static_cast<uint64_t>(offset) + size;
    if (new_size > memory.size())
    {
        if constexpr (Overwrite == MemoryOverwrite::store)
        {
            assert(size == word_size);
            gas_left = grow_memory_for_store(gas_left, memory, new_size);
        }
        else if constexpr (Overwrite == MemoryOverwrite::copy)
        {
            gas_left =
                grow_memory_for_copy(memory, new_size, static_cast<uint64_t>(offset), gas_left);
        }
        else
        {
            gas_left = grow_memory(gas_left, memory, new_size);
        }
        if (gas_left < 0) [[unlikely]]
            return false;
    }

    return true;
}

/// Check memory requirements for "copy" instructions.
template <MemoryOverwrite Overwrite = MemoryOverwrite::none>
inline bool check_memory(
    int64_t& gas_left, Memory& memory, const uint256& offset, const uint256& size) noexcept
{
    if (size == 0)  // Copy of size 0 is always valid (even if offset is huge).
        return true;

    // This check has 3 same word checks with the check above.
    // However, compilers do decent although not perfect job unifying common instructions.
    // Not size > max_buffer_size, as in the offset check.
    if (((size[3] | size[2] | size[1]) != 0) || (size[0] > max_buffer_size))
        return false;

    return check_memory<Overwrite>(gas_left, memory, offset, static_cast<uint64_t>(size));
}

namespace instr::core
{

/// The "core" instruction implementations.
///
/// These are minimal EVM instruction implementations which assume:
/// - the stack requirements (overflow, underflow) have already been checked,
/// - the "base" gas const has already been charged,
/// - the `stack` pointer points to the EVM stack top element.
/// Moreover, these implementations _do not_ inform about new stack height
/// after execution. The adjustment must be performed by the caller.
inline void noop(StackTop /*stack*/) noexcept {}
inline constexpr auto pop = noop;
inline constexpr auto jumpdest = noop;

template <evmc_status_code Status>
inline TermResult stop_impl(
    StackTop /*stack*/, int64_t gas_left, ExecutionState& /*state*/) noexcept
{
    return {Status, gas_left};
}
inline constexpr auto stop = stop_impl<EVMC_SUCCESS>;
inline constexpr auto invalid = stop_impl<EVMC_INVALID_INSTRUCTION>;

inline void add(StackTop stack) noexcept
{
    stack.top() += stack.pop();
}

inline void mul(StackTop stack) noexcept
{
    stack.top() *= stack.pop();
}

inline void sub(StackTop stack) noexcept
{
    stack[1] = stack[0] - stack[1];
}

inline void div(StackTop stack) noexcept
{
    auto& v = stack[1];
    v = stack[0] / v;
}

inline void sdiv(StackTop stack) noexcept
{
    auto& v = stack[1];
    v = intx::sdivrem(stack[0], v).quot;
}

inline void mod(StackTop stack) noexcept
{
    auto& v = stack[1];
    v = stack[0] % v;
}

inline void smod(StackTop stack) noexcept
{
    auto& v = stack[1];
    v = intx::sdivrem(stack[0], v).rem;
}

inline void addmod(StackTop stack) noexcept
{
    const auto& x = stack.pop();
    const auto& y = stack.pop();
    auto& m = stack.top();
    m = intx::addmod(x, y, m);
}

inline void mulmod(StackTop stack) noexcept
{
    const auto& x = stack[0];
    const auto& y = stack[1];
    auto& m = stack[2];
    m = intx::mulmod(x, y, m);
}

inline Result exp(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    const auto& base = stack.pop();
    auto& exponent = stack.top();

    const auto exponent_significant_bytes =
        static_cast<int>(intx::count_significant_bytes(exponent));
    const auto exponent_cost = state.rev >= Revision::SPURIOUS_DRAGON ? 50 : 10;
    const auto additional_cost = exponent_significant_bytes * exponent_cost;
    if ((gas_left -= additional_cost) < 0)
        return {EVMC_OUT_OF_GAS, gas_left};

    exponent = intx::exp(base, exponent);
    return {EVMC_SUCCESS, gas_left};
}

inline void signextend(StackTop stack) noexcept
{
    const auto& ext = stack.pop();
    auto& x = stack.top();

    if (ext < 31)  // For 31 we also don't need to do anything.
    {
        const auto e = ext[0];  // uint256 -> uint64.
        const auto sign_word_index =
            static_cast<size_t>(e / sizeof(e));      // Index of the word with the sign bit.
        const auto sign_byte_index = e % sizeof(e);  // Index of the sign byte in the sign word.
        auto& sign_word = x[sign_word_index];

        const auto sign_byte_offset = sign_byte_index * 8;
        const auto sign_byte = sign_word >> sign_byte_offset;  // Move sign byte to position 0.

        // Sign-extend the "sign" byte and move it to the right position. Value bits are zeros.
        const auto sext_byte = static_cast<uint64_t>(int64_t{static_cast<int8_t>(sign_byte)});
        const auto sext = sext_byte << sign_byte_offset;

        const auto sign_mask = ~uint64_t{0} << sign_byte_offset;
        const auto value = sign_word & ~sign_mask;  // Reset extended bytes.
        sign_word = sext | value;                   // Combine the result word.

        // Produce bits (all zeros or ones) for extended words. This is done by SAR of
        // the sign-extended byte. Shift by any value 7-63 would work.
        const auto sign_ex = static_cast<uint64_t>(static_cast<int64_t>(sext_byte) >> 8);

        for (size_t i = 3; i > sign_word_index; --i)
            x[i] = sign_ex;  // Clear extended words.
    }
}

inline void lt(StackTop stack) noexcept
{
    const auto& x = stack.pop();
    stack[0] = uint64_t{x < stack[0]};
}

inline void gt(StackTop stack) noexcept
{
    const auto& x = stack.pop();
    stack[0] = uint64_t{stack[0] < x};  // Arguments are swapped and < is used.
}

inline void slt(StackTop stack) noexcept
{
    const auto& x = stack.pop();
    stack[0] = uint64_t{slt(x, stack[0])};
}

inline void sgt(StackTop stack) noexcept
{
    const auto& x = stack.pop();
    stack[0] = uint64_t{slt(stack[0], x)};  // Arguments are swapped and SLT is used.
}

inline void eq(StackTop stack) noexcept
{
    stack[1] = uint64_t{stack[0] == stack[1]};
}

inline void iszero(StackTop stack) noexcept
{
    stack.top() = uint64_t{stack.top() == 0};
}

inline void and_(StackTop stack) noexcept
{
    stack.top() &= stack.pop();
}

inline void or_(StackTop stack) noexcept
{
    stack.top() |= stack.pop();
}

inline void xor_(StackTop stack) noexcept
{
    stack.top() ^= stack.pop();
}

inline void not_(StackTop stack) noexcept
{
    stack.top() = ~stack.top();
}

inline void byte(StackTop stack) noexcept
{
    const auto& n = stack.pop();
    auto& x = stack.top();

    const bool n_valid = n < 32;
    const uint64_t byte_mask = (n_valid ? 0xff : 0);

    const auto index = 31 - static_cast<unsigned>(n[0] % 32);
    const auto word = x[index / 8];
    const auto byte_index = index % 8;
    const auto byte = (word >> (byte_index * 8)) & byte_mask;
    x = byte;
}

inline void shl(StackTop stack) noexcept
{
    stack.top() <<= stack.pop();
}

inline void shr(StackTop stack) noexcept
{
    stack.top() >>= stack.pop();
}

inline void sar(StackTop stack) noexcept
{
    const auto& y = stack.pop();
    auto& x = stack.top();

    const bool is_neg = static_cast<int64_t>(x[3]) < 0;  // Inspect the top bit (words are LE).
    const auto sign_mask = is_neg ? ~uint256{} : uint256{};

    const auto mask_shift = (y < 256) ? (256 - y[0]) : 0;
    x = (x >> y) | (sign_mask << mask_shift);
}

inline void clz(StackTop stack) noexcept
{
    stack.top() = clz(stack.top());
}

inline Result keccak256(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    const auto& index = stack.pop();
    auto& size = stack.top();

    if (!check_memory(gas_left, state.memory, index, size))
        return {EVMC_OUT_OF_GAS, gas_left};

    const auto i = static_cast<size_t>(index);
    const auto s = static_cast<size_t>(size);
    const auto w = num_words(s);
    const auto cost = w * 6;
    if ((gas_left -= cost) < 0)
        return {EVMC_OUT_OF_GAS, gas_left};

    auto data = s != 0 ? &state.memory[i] : nullptr;
    size = intx::be::load<uint256>(ethash::keccak256(data, s));
    return {EVMC_SUCCESS, gas_left};
}


inline void address(StackTop stack, ExecutionState& state) noexcept
{
    stack.push(intx::be::load<uint256>(state.msg->recipient));
}

inline Result balance(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    auto& x = stack.top();
    const auto addr = intx::be::trunc<evmc::address>(x);

    if (state.rev >= Revision::BERLIN && state.host.access_account(addr) == EVMC_ACCESS_COLD)
    {
        if ((gas_left -= additional_cold_account_access(state.rev)) < 0)
            return {EVMC_OUT_OF_GAS, gas_left};
    }

    x = intx::be::load<uint256>(state.host.get_balance(addr));
    return {EVMC_SUCCESS, gas_left};
}

inline void origin(StackTop stack, ExecutionState& state) noexcept
{
    stack.push(intx::be::load<uint256>(state.get_tx_context().tx_origin));
}

inline void caller(StackTop stack, ExecutionState& state) noexcept
{
    stack.push(intx::be::load<uint256>(state.msg->sender));
}

inline void callvalue(StackTop stack, ExecutionState& state) noexcept
{
    stack.push(intx::be::load<uint256>(state.msg->value));
}

inline void calldataload(StackTop stack, ExecutionState& state) noexcept
{
    auto& index256 = stack.top();
    const auto index = index256[0];
    const auto high = index256[3] | index256[2] | index256[1];
    const auto input_size = state.msg->input_size;

    if (high != 0 || index >= input_size) [[unlikely]]
    {
        index256 = 0;
    }
    else if (input_size - index >= 32) [[likely]]
    {
        // The whole word is in the input.
        index256 = intx::be::unsafe::load<uint256>(&state.msg->input_data[index]);
    }
    else
    {
        // The input ends inside the word: the rest of it is zeros.
        // TODO: If we can cheaply add or guarantee padding after the input,
        // the tail can be loaded as a full word and masked.
        const auto begin = static_cast<size_t>(index);
        uint8_t data[32] = {};
        std::memcpy(data, &state.msg->input_data[begin], input_size - begin);
        index256 = intx::be::load<uint256>(data);
    }
}

inline void calldatasize(StackTop stack, ExecutionState& state) noexcept
{
    stack.push(state.msg->input_size);
}

inline Result calldatacopy(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    const auto& mem_index = stack.pop();
    const auto& input_index = stack.pop();
    const auto& size = stack.pop();

    if (!check_memory<MemoryOverwrite::copy>(gas_left, state.memory, mem_index, size))
        return {EVMC_OUT_OF_GAS, gas_left};

    const auto dst = static_cast<size_t>(mem_index);
    const auto src = state.msg->input_size < input_index ? state.msg->input_size :
                                                           static_cast<size_t>(input_index);
    const auto s = static_cast<size_t>(size);
    const auto copy_size = std::min(s, state.msg->input_size - src);

    if (const auto cost = copy_cost(s); (gas_left -= cost) < 0)
        return {EVMC_OUT_OF_GAS, gas_left};

    if (copy_size > 0)
        std::memcpy(&state.memory[dst], &state.msg->input_data[src], copy_size);

    if (s - copy_size > 0)
        std::memset(&state.memory[dst + copy_size], 0, s - copy_size);

    return {EVMC_SUCCESS, gas_left};
}

inline void codesize(StackTop stack, ExecutionState& state) noexcept
{
    stack.push(state.code.size());
}

inline Result codecopy(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    // TODO: Similar to calldatacopy().

    const auto& mem_index = stack.pop();
    const auto& input_index = stack.pop();
    const auto& size = stack.pop();

    if (!check_memory<MemoryOverwrite::copy>(gas_left, state.memory, mem_index, size))
        return {EVMC_OUT_OF_GAS, gas_left};

    const auto code_size = state.code.size();
    const auto dst = static_cast<size_t>(mem_index);
    const auto src = code_size < input_index ? code_size : static_cast<size_t>(input_index);
    const auto s = static_cast<size_t>(size);
    const auto copy_size = std::min(s, code_size - src);

    if (const auto cost = copy_cost(s); (gas_left -= cost) < 0)
        return {EVMC_OUT_OF_GAS, gas_left};

    // TODO: Add unit tests for each combination of conditions.
    if (copy_size > 0)
        std::memcpy(&state.memory[dst], &state.code[src], copy_size);

    if (s - copy_size > 0)
        std::memset(&state.memory[dst + copy_size], 0, s - copy_size);

    return {EVMC_SUCCESS, gas_left};
}


inline void gasprice(StackTop stack, ExecutionState& state) noexcept
{
    stack.push(intx::be::load<uint256>(state.get_tx_context().tx_gas_price));
}

inline void basefee(StackTop stack, ExecutionState& state) noexcept
{
    stack.push(intx::be::load<uint256>(state.get_tx_context().block_base_fee));
}

inline void blobhash(StackTop stack, ExecutionState& state) noexcept
{
    auto& index = stack.top();
    const auto& tx = state.get_tx_context();

    index = (index < tx.blob_hashes_count) ?
                intx::be::load<uint256>(tx.blob_hashes[static_cast<size_t>(index)]) :
                0;
}

inline void blobbasefee(StackTop stack, ExecutionState& state) noexcept
{
    stack.push(intx::be::load<uint256>(state.get_tx_context().blob_base_fee));
}

inline void slotnum(StackTop stack, ExecutionState& state) noexcept
{
    stack.push(state.get_tx_context().block_slot_number);
}

inline Result extcodesize(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    auto& x = stack.top();
    const auto addr = intx::be::trunc<evmc::address>(x);

    if (state.rev >= Revision::BERLIN && state.host.access_account(addr) == EVMC_ACCESS_COLD)
    {
        if ((gas_left -= additional_cold_account_access(state.rev)) < 0)
            return {EVMC_OUT_OF_GAS, gas_left};
    }

    x = state.host.get_code_size(addr);
    return {EVMC_SUCCESS, gas_left};
}

inline Result extcodecopy(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    const auto addr = intx::be::trunc<evmc::address>(stack.pop());
    const auto& mem_index = stack.pop();
    const auto& input_index = stack.pop();
    const auto& size = stack.pop();

    if (!check_memory<MemoryOverwrite::copy>(gas_left, state.memory, mem_index, size))
        return {EVMC_OUT_OF_GAS, gas_left};

    const auto s = static_cast<size_t>(size);
    if (const auto cost = copy_cost(s); (gas_left -= cost) < 0)
        return {EVMC_OUT_OF_GAS, gas_left};

    if (state.rev >= Revision::BERLIN && state.host.access_account(addr) == EVMC_ACCESS_COLD)
    {
        if ((gas_left -= additional_cold_account_access(state.rev)) < 0)
            return {EVMC_OUT_OF_GAS, gas_left};
    }

    // The account is read even for a 0-byte copy, whose memory offset may be out of bounds.
    const auto src =
        (max_buffer_size < input_index) ? max_buffer_size : static_cast<size_t>(input_index);
    const auto dst = static_cast<size_t>(mem_index);
    const auto num_bytes_copied =
        state.host.copy_code(addr, src, s != 0 ? &state.memory[dst] : nullptr, s);
    assert(num_bytes_copied <= s);
    if (const auto num_bytes_to_clear = s - num_bytes_copied; num_bytes_to_clear > 0)
        std::memset(&state.memory[dst + num_bytes_copied], 0, num_bytes_to_clear);

    return {EVMC_SUCCESS, gas_left};
}

inline void returndatasize(StackTop stack, ExecutionState& state) noexcept
{
    stack.push(state.return_data.size());
}

inline Result returndatacopy(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    const auto& mem_index = stack.pop();
    const auto& input_index = stack.pop();
    const auto& size = stack.pop();

    if (!check_memory<MemoryOverwrite::copy>(gas_left, state.memory, mem_index, size))
        return {EVMC_OUT_OF_GAS, gas_left};

    const auto dst = static_cast<size_t>(mem_index);
    const auto s = static_cast<size_t>(size);

    if (state.return_data.size() < input_index)
        return {EVMC_INVALID_MEMORY_ACCESS, gas_left};
    const auto src = static_cast<size_t>(input_index);

    if (src + s > state.return_data.size())
        return {EVMC_INVALID_MEMORY_ACCESS, gas_left};

    if (const auto cost = copy_cost(s); (gas_left -= cost) < 0)
        return {EVMC_OUT_OF_GAS, gas_left};

    if (s > 0)
        std::memcpy(&state.memory[dst], &state.return_data[src], s);

    return {EVMC_SUCCESS, gas_left};
}

inline Result extcodehash(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    auto& x = stack.top();
    const auto addr = intx::be::trunc<evmc::address>(x);

    if (state.rev >= Revision::BERLIN && state.host.access_account(addr) == EVMC_ACCESS_COLD)
    {
        if ((gas_left -= additional_cold_account_access(state.rev)) < 0)
            return {EVMC_OUT_OF_GAS, gas_left};
    }

    x = intx::be::load<uint256>(state.host.get_code_hash(addr));
    return {EVMC_SUCCESS, gas_left};
}


inline void blockhash(StackTop stack, ExecutionState& state) noexcept
{
    auto& number = stack.top();

    const auto upper_bound = state.get_tx_context().block_number;
    const auto lower_bound = std::max(upper_bound - 256, decltype(upper_bound){0});
    const auto n = static_cast<int64_t>(number);
    const auto header =
        (number < upper_bound && n >= lower_bound) ? state.host.get_block_hash(n) : evmc::bytes32{};
    number = intx::be::load<uint256>(header);
}

inline void coinbase(StackTop stack, ExecutionState& state) noexcept
{
    stack.push(intx::be::load<uint256>(state.get_tx_context().block_coinbase));
}

inline void timestamp(StackTop stack, ExecutionState& state) noexcept
{
    // TODO: Add tests for negative timestamp?
    stack.push(static_cast<uint64_t>(state.get_tx_context().block_timestamp));
}

inline void number(StackTop stack, ExecutionState& state) noexcept
{
    // TODO: Add tests for negative block number?
    stack.push(static_cast<uint64_t>(state.get_tx_context().block_number));
}

inline void prevrandao(StackTop stack, ExecutionState& state) noexcept
{
    stack.push(intx::be::load<uint256>(state.get_tx_context().block_prev_randao));
}

inline void gaslimit(StackTop stack, ExecutionState& state) noexcept
{
    stack.push(static_cast<uint64_t>(state.get_tx_context().block_gas_limit));
}

inline void chainid(StackTop stack, ExecutionState& state) noexcept
{
    stack.push(intx::be::load<uint256>(state.get_tx_context().chain_id));
}

inline void selfbalance(StackTop stack, ExecutionState& state) noexcept
{
    // TODO: introduce selfbalance in EVMC?
    stack.push(intx::be::load<uint256>(state.host.get_balance(state.msg->recipient)));
}

inline Result mload(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    auto& index = stack.top();

    if (!check_memory(gas_left, state.memory, index, 32))
        return {EVMC_OUT_OF_GAS, gas_left};

    index = intx::be::unsafe::load<uint256>(&state.memory[static_cast<size_t>(index)]);
    return {EVMC_SUCCESS, gas_left};
}

inline Result mstore(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    const auto& index = stack.pop();
    const auto& value = stack.pop();

    if (!check_memory<MemoryOverwrite::store>(gas_left, state.memory, index, 32))
        return {EVMC_OUT_OF_GAS, gas_left};

    intx::be::unsafe::store(&state.memory[static_cast<size_t>(index)], value);
    return {EVMC_SUCCESS, gas_left};
}

inline Result mstore8(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    const auto& index = stack.pop();
    const auto& value = stack.pop();

    if (!check_memory(gas_left, state.memory, index, 1))
        return {EVMC_OUT_OF_GAS, gas_left};

    state.memory[static_cast<size_t>(index)] = static_cast<uint8_t>(value);
    return {EVMC_SUCCESS, gas_left};
}

Result sload(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept;

Result sstore(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept;

/// Internal jump implementation for JUMP/JUMPI instructions.
inline code_iterator jump_impl(ExecutionState& state, const uint256& dst) noexcept
{
    const auto hi_part_is_nonzero = (dst[3] | dst[2] | dst[1]) != 0;
    if (hi_part_is_nonzero || dst[0] >= state.code.size() ||
        !state.jumpdest_bitset.test(static_cast<size_t>(dst[0]))) [[unlikely]]
    {
        state.status = EVMC_BAD_JUMP_DESTINATION;
        return nullptr;
    }

    // The code is never null, so the dispatch loop need not test the returned target for null.
    INTX_REQUIRE(state.code.data() != nullptr);
    return &state.code[static_cast<size_t>(dst[0])];
}

/// JUMP instruction implementation.
inline code_iterator jump(StackTop stack, ExecutionState& state, code_iterator /*pos*/) noexcept
{
    return jump_impl(state, stack.pop());
}

/// JUMPI instruction implementation.
inline code_iterator jumpi(StackTop stack, ExecutionState& state, code_iterator pos) noexcept
{
    const auto& dst = stack.pop();
    const auto& cond = stack.pop();
    return cond ? jump_impl(state, dst) : pos + 1;
}

inline code_iterator pc(StackTop stack, ExecutionState& state, code_iterator pos) noexcept
{
    stack.push(static_cast<uint64_t>(pos - state.code.data()));
    return pos + 1;
}

inline void msize(StackTop stack, ExecutionState& state) noexcept
{
    stack.push(state.memory.size());
}

inline Result gas(StackTop stack, int64_t gas_left, ExecutionState& /*state*/) noexcept
{
    stack.push(static_cast<uint64_t>(gas_left));
    return {EVMC_SUCCESS, gas_left};
}

inline void tload(StackTop stack, ExecutionState& state) noexcept
{
    auto& x = stack.top();
    const auto key = intx::be::store<evmc::bytes32>(x);
    const auto value = state.host.get_transient_storage(state.msg->recipient, key);
    x = intx::be::load<uint256>(value);
}

inline Result tstore(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    if (state.in_static_mode())
        return {EVMC_STATIC_MODE_VIOLATION, gas_left};

    const auto key = intx::be::store<evmc::bytes32>(stack.pop());
    const auto value = intx::be::store<evmc::bytes32>(stack.pop());
    state.host.set_transient_storage(state.msg->recipient, key, value);
    return {EVMC_SUCCESS, gas_left};
}

inline void push0(StackTop stack) noexcept
{
    stack.push({});
}


template <size_t Len>
inline uint64_t load_partial_push_data(code_iterator pos) noexcept
{
    static_assert(Len > 4 && Len < 8);

    // It loads up to 3 additional bytes.
    return intx::be::unsafe::load<uint64_t>(pos) >> (8 * (sizeof(uint64_t) - Len));
}

template <>
inline uint64_t load_partial_push_data<1>(code_iterator pos) noexcept
{
    return pos[0];
}

template <>
inline uint64_t load_partial_push_data<2>(code_iterator pos) noexcept
{
    return intx::be::unsafe::load<uint16_t>(pos);
}

template <>
inline uint64_t load_partial_push_data<3>(code_iterator pos) noexcept
{
    // It loads 1 additional byte.
    return intx::be::unsafe::load<uint32_t>(pos) >> 8;
}

template <>
inline uint64_t load_partial_push_data<4>(code_iterator pos) noexcept
{
    return intx::be::unsafe::load<uint32_t>(pos);
}

/// PUSH instruction implementation.
/// @tparam Len The number of push data bytes, e.g. PUSH3 is push<3>.
///
/// It assumes that at least 32 bytes of data are available, so code padding is required.
template <size_t Len>
inline code_iterator push(StackTop stack, ExecutionState& /*state*/, code_iterator pos) noexcept
{
    using word_type = uint256::word_type;
    static constexpr auto NUM_FULL_WORDS = Len / sizeof(word_type);
    static constexpr auto NUM_PARTIAL_BYTES = Len % sizeof(word_type);

    stack.push({});
    auto& r = stack.top();
    pos += 1;  // Skip the opcode.

    // Load the top partial word.
    if constexpr (NUM_PARTIAL_BYTES != 0)
    {
        r[NUM_FULL_WORDS] = load_partial_push_data<NUM_PARTIAL_BYTES>(pos);
        pos += NUM_PARTIAL_BYTES;
    }

    // Load full words.
    if constexpr (NUM_FULL_WORDS != 0)
    {
        for (size_t i = 0; i < NUM_FULL_WORDS; ++i)
        {
            r[NUM_FULL_WORDS - 1 - i] = intx::be::unsafe::load<word_type>(pos);
            pos += sizeof(word_type);
        }
    }

    return pos;
}

/// DUP instruction implementation.
/// @tparam N  The number as in the instruction definition, e.g. DUP3 is dup<3>.
template <int N>
inline void dup(StackTop stack) noexcept
{
    static_assert(N >= 1 && N <= 16);
    stack.push(stack[N - 1]);
}

/// SWAP instruction implementation.
/// @tparam N  The number as in the instruction definition, e.g. SWAP3 is swap<3>.
template <int N>
inline void swap(StackTop stack) noexcept
{
    static_assert(N >= 1 && N <= 16);
    fast_swap(stack.top(), stack[N]);
}

inline code_iterator dupn(StackTop stack, ExecutionState& state, code_iterator pos) noexcept
{
    const auto n = decode_dupn_swapn_imm(pos[1]);
    if (!n)
    {
        state.status = EVMC_UNDEFINED_INSTRUCTION;
        return nullptr;
    }

    // Stack overflow is checked by check_requirements() (stack_height_change=+1).
    const auto stack_size = stack.end() - state.stack_space.bottom();
    if (*n > stack_size)
    {
        state.status = EVMC_STACK_UNDERFLOW;
        return nullptr;
    }

    stack.push(stack[*n - 1]);
    return pos + 2;
}

inline code_iterator swapn(StackTop stack, ExecutionState& state, code_iterator pos) noexcept
{
    const auto n = decode_dupn_swapn_imm(pos[1]);
    if (!n)
    {
        state.status = EVMC_UNDEFINED_INSTRUCTION;
        return nullptr;
    }

    if (const auto stack_size = stack.end() - state.stack_space.bottom(); *n >= stack_size)
    {
        state.status = EVMC_STACK_UNDERFLOW;
        return nullptr;
    }

    fast_swap(stack.top(), stack[*n]);
    return pos + 2;
}

inline code_iterator exchange(StackTop stack, ExecutionState& state, code_iterator pos) noexcept
{
    const auto decoded = decode_exchange_imm(pos[1]);
    if (!decoded)
    {
        state.status = EVMC_UNDEFINED_INSTRUCTION;
        return nullptr;
    }

    const auto [n, m] = *decoded;
    if (const auto stack_size = stack.end() - state.stack_space.bottom(); m >= stack_size)
    {
        state.status = EVMC_STACK_UNDERFLOW;
        return nullptr;
    }

    fast_swap(stack[n], stack[m]);
    return pos + 2;
}

inline Result mcopy(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    const auto& dst_u256 = stack.pop();
    const auto& src_u256 = stack.pop();
    const auto& size_u256 = stack.pop();

    if (!check_memory(gas_left, state.memory, std::max(dst_u256, src_u256), size_u256))
        return {EVMC_OUT_OF_GAS, gas_left};

    const auto dst = static_cast<size_t>(dst_u256);
    const auto src = static_cast<size_t>(src_u256);
    const auto size = static_cast<size_t>(size_u256);

    if (const auto cost = copy_cost(size); (gas_left -= cost) < 0)
        return {EVMC_OUT_OF_GAS, gas_left};

    if (size > 0)
        std::memmove(&state.memory[dst], &state.memory[src], size);

    return {EVMC_SUCCESS, gas_left};
}

template <size_t NumTopics>
inline Result log(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    static_assert(NumTopics <= 4);

    if (state.in_static_mode())
        return {EVMC_STATIC_MODE_VIOLATION, gas_left};

    const auto& offset = stack.pop();
    const auto& size = stack.pop();

    if (!check_memory(gas_left, state.memory, offset, size))
        return {EVMC_OUT_OF_GAS, gas_left};

    const auto o = static_cast<size_t>(offset);
    const auto s = static_cast<size_t>(size);

    const auto cost = static_cast<int64_t>(s) * 8;
    if ((gas_left -= cost) < 0)
        return {EVMC_OUT_OF_GAS, gas_left};

    std::array<evmc::bytes32, NumTopics> topics;  // NOLINT(cppcoreguidelines-pro-type-member-init)
    if constexpr (NumTopics > 0)
    {
        for (auto& topic : topics)
            topic = intx::be::store<evmc::bytes32>(stack.pop());
    }

    const auto data = s != 0 ? &state.memory[o] : nullptr;
    state.host.emit_log(state.msg->recipient, data, s, topics.data(), NumTopics);
    return {EVMC_SUCCESS, gas_left};
}


template <Opcode Op>
Result call_impl(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept;
inline constexpr auto call = call_impl<OP_CALL>;
inline constexpr auto callcode = call_impl<OP_CALLCODE>;
inline constexpr auto delegatecall = call_impl<OP_DELEGATECALL>;
inline constexpr auto staticcall = call_impl<OP_STATICCALL>;

template <Opcode Op>
Result create_impl(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept;
inline constexpr auto create = create_impl<OP_CREATE>;
inline constexpr auto create2 = create_impl<OP_CREATE2>;

template <evmc_status_code StatusCode>
inline TermResult return_impl(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    const auto& offset = stack[0];
    const auto& size = stack[1];

    if (!check_memory(gas_left, state.memory, offset, size))
        return {EVMC_OUT_OF_GAS, gas_left};

    state.output_size = static_cast<size_t>(size);
    if (state.output_size != 0)
        state.output_offset = static_cast<size_t>(offset);
    return {StatusCode, gas_left};
}
inline constexpr auto return_ = return_impl<EVMC_SUCCESS>;
inline constexpr auto revert = return_impl<EVMC_REVERT>;

inline TermResult selfdestruct(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    if (state.in_static_mode())
        return {EVMC_STATIC_MODE_VIOLATION, gas_left};

    const auto beneficiary = intx::be::trunc<evmc::address>(stack[0]);

    if (state.rev >= Revision::BERLIN && state.host.access_account(beneficiary) == EVMC_ACCESS_COLD)
    {
        if ((gas_left -= cold_account_access(state.rev)) < 0)
            return {EVMC_OUT_OF_GAS, gas_left};
    }

    if (state.rev >= Revision::TANGERINE_WHISTLE)
    {
        if (state.rev == Revision::TANGERINE_WHISTLE ||
            state.host.get_balance(state.msg->recipient))
        {
            // After TANGERINE_WHISTLE apply additional cost of
            // sending value to a non-existing account.
            if (!state.host.account_exists(beneficiary))
            {
                if (state.rev >= Revision::AMSTERDAM)
                {
                    // Balance update costs ACCOUNT_WRITE, charged first so in case of OOG
                    // the state-gas is not consumed.
                    if ((gas_left -= ACCOUNT_WRITE) < 0)
                        return {EVMC_OUT_OF_GAS, gas_left};
                    if (!state.state_gas.charge(gas_left, NEW_ACCOUNT_STATE_GAS))
                        return {EVMC_OUT_OF_GAS, gas_left};
                }
                else
                {
                    if ((gas_left -= 25000) < 0)
                        return {EVMC_OUT_OF_GAS, gas_left};
                }
            }
        }
    }

    const auto first_time = state.host.selfdestruct(state.msg->recipient, beneficiary);

    if (first_time && state.rev < Revision::LONDON)
        state.gas_refund += 24000;

    return {EVMC_SUCCESS, gas_left};
}


/// Maps an opcode to the instruction implementation.
///
/// The set of template specializations which map opcodes `Op` to the function
/// implementing the instruction identified by the opcode.
///     instr::impl<OP_DUP1>(/*...*/);
/// The unspecialized template is invalid and should never to used.
template <Opcode Op>
inline constexpr auto impl = nullptr;

#undef ON_OPCODE_IDENTIFIER
#define ON_OPCODE_IDENTIFIER(OPCODE, IDENTIFIER) \
    template <>                                  \
    inline constexpr auto impl<OPCODE> = IDENTIFIER;  // opcode -> implementation
MAP_OPCODES
#undef ON_OPCODE_IDENTIFIER
#define ON_OPCODE_IDENTIFIER ON_OPCODE_IDENTIFIER_DEFAULT
}  // namespace instr::core
}  // namespace evmone
