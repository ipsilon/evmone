// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "execution_state.hpp"

namespace evmone
{
/// Returns true if the frame of an execution with @p gas fits in @p size bytes: its stack space and
/// the largest EVM memory the gas can pay for, up to MAX_MEMORY_SIZE.
[[nodiscard]] constexpr bool frame_fits(size_t size, int64_t gas) noexcept
{
    if (size < StackSpace::SIZE)
        return false;

    const auto words = uint64_t{(size - StackSpace::SIZE) / 32};
    if (words >= MAX_MEMORY_SIZE / 32)
        return true;

    // The memory cost grows with the size: the largest affordable memory fits in the words
    // if one more word is unaffordable.
    const auto n = words + 1;
    return static_cast<int64_t>(3 * n + n * n / 512) > gas;
}

/// A segment: memory for the frames of executions, uninitialized.
class Segment
{
    struct alignas(32) Word
    {
        uint8_t bytes[32];
    };

    std::unique_ptr<Word[]> m_words;

    size_t m_size;

public:
    /// Allocates a segment of @p size bytes, a multiple of 32.
    explicit Segment(size_t size) noexcept
      : m_words{std::make_unique_for_overwrite<Word[]>(size / 32)}, m_size{size}
    {
        assert(size % 32 == 0);
    }

    /// Returns the pointer to the segment's memory, aligned to 32 bytes.
    [[nodiscard]] uint8_t* data() const noexcept { return m_words[0].bytes; }

    /// Returns the size of the segment in bytes.
    [[nodiscard]] size_t size() const noexcept { return m_size; }
};

/// The VM context: the resources reused by executions, the execution states of all call depths
/// and the segments for their EVM stacks and memories.
///
/// An execution's frame holds its EVM stack space and then the reservation of its EVM memory: the
/// rest of the segment. The frame starts where the memory of the execution it is nested in
/// currently ends, which doesn't change before the nested execution ends. If the largest memory
/// the gas can pay for doesn't fit, the frame starts the next segment, allocated as needed.
/// The segments are kept until the context is destroyed.
class EVMC_EXPORT VMContext
{
public:
    /// The size of a segment, and of the first one, allocated with the context. The frame of an
    /// execution with 2^24 gas (the transaction gas limit cap of EIP-7825) needs 2.8 MiB,
    /// with 500M gas 15.5 MiB.
    static constexpr size_t SEGMENT_SIZE = size_t{16} << 20;

    /// The size of a segment for a frame that doesn't fit in SEGMENT_SIZE. It holds two of the
    /// largest frames, so that the frames of the nested executions, which start after the memory
    /// of the first one, also fit.
    static constexpr size_t LARGE_SEGMENT_SIZE = 2 * (StackSpace::SIZE + MAX_MEMORY_SIZE);

private:
    /// The execution state of a call depth and its frame placement.
    struct Frame
    {
        ExecutionState state;

        /// The frame of the execution this one is nested in, or null.
        Frame* caller = nullptr;

        /// The index of the frame's segment.
        size_t segment = 0;
    };

    std::vector<Frame> m_frames;

    std::vector<Segment> m_segments;

    /// The frame of the innermost execution, or null.
    Frame* m_top = nullptr;

public:
    VMContext() noexcept;

    VMContext(const VMContext&) = delete;
    VMContext& operator=(const VMContext&) = delete;

    /// Returns the execution state of the message depth, reset for the execution of the message,
    /// with the stack space and memory in a new frame. leave() ends the execution.
    /// Requires msg.depth ≤ 1024.
    [[nodiscard]] ExecutionState& enter(const evmc_message& msg, evmc_revision rev,
        const evmc_host_interface& host, evmc_host_context* ctx, bytes_view code) noexcept;

    /// Ends the innermost execution and releases its frame.
    void leave() noexcept;
};
}  // namespace evmone
