// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2021 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "tracing.hpp"
#include <evmc/evmc.hpp>

#if defined(_MSC_VER) && !defined(__clang__)
#define EVMONE_CGOTO_SUPPORTED 0
#else
#define EVMONE_CGOTO_SUPPORTED 1
#endif

namespace evmone
{
/// The evmone EVMC instance.
class VM : public evmc_vm
{
public:
    bool cgoto = EVMONE_CGOTO_SUPPORTED;

private:
    std::unique_ptr<Tracer> m_first_tracer;

public:
    VM() noexcept;

    void add_tracer(std::unique_ptr<Tracer> tracer) noexcept
    {
        // Find the first empty unique_ptr and assign the new tracer to it.
        auto* end = &m_first_tracer;
        while (*end)
            end = &(*end)->m_next_tracer;
        *end = std::move(tracer);
    }

    void remove_tracers() noexcept { m_first_tracer.reset(); }

    [[nodiscard]] Tracer* get_tracer() const noexcept { return m_first_tracer.get(); }
};

/// Executes the message with the interpreter that the VM configuration selects.
/// Requires msg.depth ≤ 1024. The VM context rules of evmc_execute_fn apply.
inline evmc::Result execute(VM& vm, VMContext& vm_ctx, evmc::Host& host, Revision rev,
    const evmc_message& msg, evmc::bytes_view code) noexcept
{
    return evmc::Result{vm.execute(&vm, vm_ctx, &evmc::Host::get_interface(), host.to_context(),
        rev, &msg, code.data(), code.size())};
}
}  // namespace evmone
