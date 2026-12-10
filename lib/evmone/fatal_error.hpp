// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <evmone/evmone.hpp>

namespace evmone
{
/// Prints the message to stderr and aborts the process.
[[noreturn, gnu::cold]] EVMONE_EXPORT void fatal_error(const char* message) noexcept;

/// Aborts the process with the message if the condition is false.
/// Unlike assert(), it is checked in all builds: use it for violations of the API contract
/// by the caller and for resource exhaustion, not for evmone's own invariants.
inline void abort_unless(bool condition, const char* message) noexcept
{
    if (!condition) [[unlikely]]
        fatal_error(message);
}
}  // namespace evmone
