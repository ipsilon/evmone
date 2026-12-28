// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <evmone/evmone.hpp>
#include <gtest/gtest.h>

namespace evmone::test
{
/// The test fixture with an evmone VM and a VM context created for each test suite.
struct VMFixture : testing::Test
{
    static inline VMPtr vm;
    static inline VMContextPtr vm_ctx;

    static void SetUpTestSuite()
    {
        vm = create_vm();
        vm_ctx = create_vm_context();
    }

    static void TearDownTestSuite()
    {
        vm = {};
        vm_ctx = {};
    }
};
}  // namespace evmone::test
