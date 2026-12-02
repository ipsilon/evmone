// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <evmc/evmc.hpp>
#include <evmone/evmone.h>
#include <evmone/evmone.hpp>
#include <gtest/gtest.h>

namespace evmone::test
{
/// The test fixture with an evmone VM and a VM context created for each test suite.
struct VMFixture : testing::Test
{
    static inline evmc::VM vm;
    static inline VMContextPtr vm_ctx;

    static void SetUpTestSuite()
    {
        vm = evmc::VM{evmc_create_evmone()};
        vm_ctx = create_vm_context();
    }

    static void TearDownTestSuite()
    {
        vm = {};
        vm_ctx = {};
    }
};
}  // namespace evmone::test
