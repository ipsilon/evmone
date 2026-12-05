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
///
/// The context allocates memory for the EVM stacks and memories of its executions: 16 MiB when
/// created and more when they don't fit. The memory it holds only grows until it is destroyed.
/// An execution whose EVM memory exceeds 64 MiB aborts the process. The memory expansion to it
/// costs over 8e9 gas, more than a transaction can have since Osaka (EIP-7825). For other
/// executions, such as transactions before Osaka, the host must keep the gas below 8e9.
///
/// If a call returns more gas than it was given, which the API forbids, the process can abort
/// when the EVM memory of the caller grows. An execution nested in another at the same or a lower
/// depth, also forbidden, aborts the process when it starts.
EVMC_EXPORT VMContextPtr create_vm_context() noexcept;
}  // namespace evmone
