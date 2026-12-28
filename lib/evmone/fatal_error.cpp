// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "fatal_error.hpp"
#include <cstdio>
#include <cstdlib>

namespace evmone
{
void fatal_error(const char* message) noexcept
{
    std::fputs("evmone: ", stderr);
    std::fputs(message, stderr);
    std::fputc('\n', stderr);
    std::abort();
}
}  // namespace evmone
