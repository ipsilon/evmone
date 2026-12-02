// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <evmc/utils.h>
#include <memory>

namespace evmone
{
class VMContext;

struct VMContextDeleter
{
    // TODO(GCC-13): Make it static.
    EVMC_EXPORT void operator()(VMContext* vm_ctx) const noexcept;
};

/// The owning pointer to a VM context.
using VMContextPtr = std::unique_ptr<VMContext, VMContextDeleter>;

/// Creates a VM context for the evmone VMs. The result is never null.
///
/// Any evmone VM can execute with the context. Executions with different contexts may run at
/// the same time if at most one of them has tracing enabled. A context should be reused.
EVMC_EXPORT VMContextPtr create_vm_context() noexcept;
}  // namespace evmone
