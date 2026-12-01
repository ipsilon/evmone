// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <evmc/evmc.hpp>
#include <evmone/evmone.h>
#include <gtest/gtest.h>

namespace evmone::test
{
/// The test fixture with an evmone VM created for each test suite.
struct VMFixture : testing::Test
{
    static inline evmc::VM vm;

    static void SetUpTestSuite() { vm = evmc::VM{evmc_create_evmone()}; }
    static void TearDownTestSuite() { vm = {}; }
};
}  // namespace evmone::test
