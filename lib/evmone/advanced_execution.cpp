// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2019 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "advanced_execution.hpp"
#include "advanced_analysis.hpp"
#include "vm_context.hpp"

namespace evmone::advanced
{
evmc_result execute(VMContext& vm_ctx, const evmc_host_interface& host, evmc_host_context* ctx,
    evmc_revision rev, const evmc_message& msg, bytes_view code,
    const AdvancedCodeAnalysis& analysis) noexcept
{
    auto& base = vm_ctx.acquire_execution_state(msg);
    base.reset(msg, rev, host, ctx, code);
    AdvancedExecutionState state{base, analysis};

    const auto* instr = analysis.instrs.data();
    while (instr != nullptr)
        instr = instr->fn(instr, state);

    const auto result = make_execution_result(base, state.gas_left);
    vm_ctx.release_execution_state(base);
    return result;
}

evmc_result execute(evmc_vm* /*unused*/, VMContext& vm_ctx, const evmc_host_interface* host,
    evmc_host_context* ctx, evmc_revision rev, const evmc_message* msg, const uint8_t* code,
    size_t code_size) noexcept
{
    const bytes_view container{code, code_size};
    const auto analysis = analyze(rev, container);
    return execute(vm_ctx, *host, ctx, rev, *msg, container, analysis);
}
}  // namespace evmone::advanced
