// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2018 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <evmc/bytes.hpp>
#include <evmc/evmc.h>
#include <evmone/evmone.hpp>

namespace evmone::advanced
{
struct AdvancedCodeAnalysis;

/// Executes the analyzed code with the execution state of the message depth in the VM context.
/// Requires msg.depth ≤ 1024. The VM context rules of evmc_execute_fn apply.
EVMONE_EXPORT evmc_result execute(VMContext& vm_ctx, const evmc_host_interface& host,
    evmc_host_context* ctx, Revision rev, const evmc_message& msg, evmc::bytes_view code,
    const AdvancedCodeAnalysis& analysis) noexcept;

/// EVMC-compatible execute() function.
EVMONE_EXPORT evmc_result execute(evmc_vm* vm, VMContext& vm_ctx, const evmc_host_interface* host,
    evmc_host_context* ctx, Revision rev, const evmc_message* msg, const uint8_t* code,
    size_t code_size) noexcept;
}  // namespace evmone::advanced
