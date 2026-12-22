// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2022 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

/// Tests checking if in-development instructions remain undefined before activation.

#include "evm_fixture.hpp"

using namespace evmone::test;

TEST_P(evm, dupn_undefined)
{
    rev = Revision::OSAKA;
    execute(push(1) + "e6" + "00");
    EXPECT_STATUS(EVMC_UNDEFINED_INSTRUCTION);
}

TEST_P(evm, swapn_undefined)
{
    rev = Revision::OSAKA;
    execute(push(1) + push(2) + "e7" + "00");
    EXPECT_STATUS(EVMC_UNDEFINED_INSTRUCTION);
}

TEST_P(evm, exchange_undefined)
{
    rev = Revision::OSAKA;
    execute(push(1) + push(2) + push(3) + "e8" + "00");
    EXPECT_STATUS(EVMC_UNDEFINED_INSTRUCTION);
}
