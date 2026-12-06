// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2019-2020 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "evm_fixture.hpp"
#include <evmone/evmone.h>

namespace evmone::test
{
namespace
{
evmc::VM advanced_vm;
evmc::VM baseline_vm;
evmc::VM bnocgoto_vm;

const char* print_vm_name(const testing::TestParamInfo<evmc::VM*>& info) noexcept
{
    if (info.param == &advanced_vm)
        return "advanced";
    if (info.param == &baseline_vm)
        return "baseline";
    if (info.param == &bnocgoto_vm)
        return "bnocgoto";
    return "unknown";
}
}  // namespace

INSTANTIATE_TEST_SUITE_P(
    evmone, evm, testing::Values(&advanced_vm, &baseline_vm, &bnocgoto_vm), print_vm_name);

void evm::SetUpTestSuite()
{
    advanced_vm = evmc::VM{evmc_create_evmone(), {{"advanced", ""}}};
    baseline_vm = evmc::VM{evmc_create_evmone()};
    bnocgoto_vm = evmc::VM{evmc_create_evmone(), {{"cgoto", "no"}}};
    vm_ctx = create_vm_context();
}

void evm::TearDownTestSuite()
{
    advanced_vm = {};
    baseline_vm = {};
    bnocgoto_vm = {};
    vm_ctx = {};
}

bool evm::is_advanced() noexcept
{
    return GetParam() == &advanced_vm;
}
}  // namespace evmone::test
