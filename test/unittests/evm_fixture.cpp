// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2019-2020 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "evm_fixture.hpp"

namespace evmone::test
{
namespace
{
VMPtr advanced_vm;
VMPtr baseline_vm;
VMPtr bnocgoto_vm;

const char* print_vm_name(const testing::TestParamInfo<VMPtr*>& info) noexcept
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
    advanced_vm = create_vm();
    advanced_vm->set_option(advanced_vm.get(), "advanced", "");
    baseline_vm = create_vm();
    bnocgoto_vm = create_vm();
    bnocgoto_vm->set_option(bnocgoto_vm.get(), "cgoto", "no");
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
