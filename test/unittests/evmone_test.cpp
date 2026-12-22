// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2019-2020 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include <evmc/evmc.hpp>
#include <evmc/mocked_host.hpp>
#include <evmone/evmone.h>
#include <evmone/evmone.hpp>
#include <evmone/vm.hpp>
#include <evmone/vm_context.hpp>
#include <gtest/gtest.h>
#include <test/utils/bytecode.hpp>
#include <csignal>

TEST(evmone, info)
{
    const auto vm = evmc_create_evmone();
    EXPECT_STREQ(vm->name, "evmone");
    EXPECT_STREQ(vm->version, PROJECT_VERSION);
    EXPECT_EQ(vm->abi_version, EVMC_ABI_VERSION);
    vm->destroy(vm);
}

TEST(evmone, version)
{
    EXPECT_EQ(evmone::version(), PROJECT_VERSION);
}

TEST(evmc, result_with_state_gas)
{
    const auto result = evmc::Result{EVMC_SUCCESS, 1, 2, {.left = 3, .spilled = 4}};
    EXPECT_EQ(result.status_code, EVMC_SUCCESS);
    EXPECT_EQ(result.gas_left, 1);
    EXPECT_EQ(result.gas_refund, 2);
    EXPECT_EQ(result.state_gas.left, 3);
    EXPECT_EQ(result.state_gas.spilled, 4);
    EXPECT_EQ(result.output_data, nullptr);
    EXPECT_EQ(result.output_size, 0);

    const auto default_result = evmc::Result{};
    EXPECT_EQ(default_result.state_gas.left, 0);
    EXPECT_EQ(default_result.state_gas.spilled, 0);

    const uint8_t output[] = {0x01};
    const auto output_result =
        evmc::Result{EVMC_REVERT, 1, 0, output, std::size(output), {.left = 5, .spilled = 6}};
    EXPECT_EQ(output_result.state_gas.left, 5);
    EXPECT_EQ(output_result.state_gas.spilled, 6);

    const auto failure_result = evmc::Result{EVMC_OUT_OF_GAS, {.left = 7}};
    EXPECT_EQ(failure_result.status_code, EVMC_OUT_OF_GAS);
    EXPECT_EQ(failure_result.gas_left, 0);
    EXPECT_EQ(failure_result.gas_refund, 0);
    EXPECT_EQ(failure_result.state_gas.left, 7);
    EXPECT_EQ(failure_result.state_gas.spilled, 0);
}

TEST(evmone, set_option_invalid)
{
    auto vm = evmc_create_evmone();
    ASSERT_NE(vm->set_option, nullptr);
    EXPECT_EQ(vm->set_option(vm, "", ""), EVMC_SET_OPTION_INVALID_NAME);
    EXPECT_EQ(vm->set_option(vm, "o", ""), EVMC_SET_OPTION_INVALID_NAME);
    EXPECT_EQ(vm->set_option(vm, "0", ""), EVMC_SET_OPTION_INVALID_NAME);
    vm->destroy(vm);
}

TEST(evmone, set_option_advanced)
{
    const auto vm = evmc_create_evmone();
    EXPECT_EQ(vm->set_option(vm, "advanced", ""), EVMC_SET_OPTION_SUCCESS);

    // This will also enable Advanced.
    EXPECT_EQ(vm->set_option(vm, "advanced", "no"), EVMC_SET_OPTION_SUCCESS);
    vm->destroy(vm);
}

TEST(evmone, set_option_cgoto)
{
    const auto vm = evmc_create_evmone();

#if EVMONE_CGOTO_SUPPORTED
    EXPECT_EQ(vm->set_option(vm, "cgoto", ""), EVMC_SET_OPTION_INVALID_VALUE);
    EXPECT_EQ(vm->set_option(vm, "cgoto", "yes"), EVMC_SET_OPTION_INVALID_VALUE);
    EXPECT_EQ(vm->set_option(vm, "cgoto", "no"), EVMC_SET_OPTION_SUCCESS);
#else
    EXPECT_EQ(vm->set_option(vm, "cgoto", "no"), EVMC_SET_OPTION_INVALID_NAME);
#endif
    vm->destroy(vm);
}

TEST(evmone, set_option_opcode_count)
{
    const auto vm = evmc_create_evmone();
    EXPECT_EQ(vm->set_option(vm, "opcode.count", ""), EVMC_SET_OPTION_SUCCESS);
    vm->destroy(vm);
}

TEST(evmone, execute_depth_above_1024)
{
    const auto vm = evmc_create_evmone();
    const evmc_host_interface host{};
    const evmc_message msg{.depth = 1025};
    const auto vm_ctx = evmone::create_vm_context();
    EXPECT_DEATH(
        {
            // Exit on abort to write the coverage profile.
            std::signal(SIGABRT, [](int) { std::exit(EXIT_FAILURE); });
            vm->execute(vm, *vm_ctx, &host, nullptr, evmone::Revision::OSAKA, &msg, nullptr, 0);
        },
        "evmone: call depth above 1024");
    vm->destroy(vm);
}

using evmone::test::bytecode;
using evmone::test::mstore;

/// The largest EVM memory of the outermost execution: the rest of a segment.
constexpr auto MAX_MEMORY_SIZE = evmone::SEGMENT_SIZE - evmone::STACK_SPACE_SIZE;

TEST(evmone, execute_max_memory)
{
    const auto vm = evmone::create_vm();
    evmc::MockedHost host;
    const evmc_message msg{.gas = std::numeric_limits<int64_t>::max()};
    const auto vm_ctx = evmone::create_vm_context();
    const auto code = mstore(MAX_MEMORY_SIZE - 32, 0);
    const auto result = evmone::execute(*vm, *vm_ctx, host, evmone::Revision::OSAKA, msg, code);
    EXPECT_EQ(result.status_code, EVMC_SUCCESS);
}

TEST(evmone, execute_above_max_memory)
{
    const auto vm = evmone::create_vm();
    evmc::MockedHost host;
    const evmc_message msg{.gas = std::numeric_limits<int64_t>::max()};
    const auto vm_ctx = evmone::create_vm_context();
    const bytecode codes[]{
        mstore(MAX_MEMORY_SIZE, 0),
        // The memory size 2^32 wraps around to 0 in 32-bit size_t.
        mstore(0xffffffe0, 0),
        // The growth by one word.
        mstore(MAX_MEMORY_SIZE - 32, 0) + mstore(MAX_MEMORY_SIZE, 0),
    };
    for (const auto& code : codes)
    {
        EXPECT_DEATH(
            {
                // Exit on abort to write the coverage profile.
                std::signal(SIGABRT, [](int) { std::exit(EXIT_FAILURE); });
                evmone::execute(*vm, *vm_ctx, host, evmone::Revision::OSAKA, msg, code);
            },
            "evmone: EVM memory too large")
            << evmc::hex(code);
    }
}
