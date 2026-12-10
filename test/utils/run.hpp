// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2019 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <evmc/evmc.hpp>
#include <evmone/evmone.hpp>
#include <iosfwd>

namespace evmone::tooling
{
int run(VM& vm, VMContext& vm_ctx, Revision rev, int64_t gas, evmc::bytes_view code,
    evmc::bytes_view input, bool create, bool bench, std::ostream& out);
}  // namespace evmone::tooling
