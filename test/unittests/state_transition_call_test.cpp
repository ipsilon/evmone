// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2024 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "../utils/bytecode.hpp"
#include "state_transition.hpp"

using namespace evmone::literals;
using namespace evmone::test;

TEST_F(state_transition, call_value_to_empty)
{
    rev = Revision::LONDON;
    static constexpr auto BENEFICIARY = 0xbe_address;
    tx.to = To;
    pre[To] = {.balance = 1, .code = call(BENEFICIARY).value(1)};
    pre[BENEFICIARY] = {};

    expect.post[To].balance = 0;
    expect.post[BENEFICIARY].balance = 1;
    expect.post[BENEFICIARY].in_diff = true;  // The received value is a real modification.
}

TEST_F(state_transition, delegatecall_static_legacy)
{
    rev = Revision::LONDON;
    // Checks if DELEGATECALL forwards the "static" flag.
    static constexpr auto CALLEE1 = 0xca11ee01_address;
    static constexpr auto CALLEE2 = 0xca11ee02_address;
    pre[CALLEE2] = {
        .storage = {{0x01_bytes32, 0xdd_bytes32}},
        .code = sstore(1, 0xcc_bytes32),
    };
    pre[CALLEE1] = {
        .storage = {{0x01_bytes32, 0xdd_bytes32}},
        .code = ret(delegatecall(CALLEE2).gas(100'000)),
    };
    tx.to = To;
    pre[To] = {
        .storage = {{0x01_bytes32, 0xdd_bytes32}, {0x02_bytes32, 0xdd_bytes32}},
        .code = sstore(1, staticcall(CALLEE1).gas(200'000)) +
                sstore(2, returndatacopy(0, 0, returndatasize()) + mload(0)),
    };

    expect.gas_used = 131480;
    // Outer call - success.
    expect.post[To].storage[0x01_bytes32] = 0x01_bytes32;
    // Inner call - no success.
    expect.post[To].storage[0x02_bytes32] = 0x00_bytes32;
    // SSTORE failed.
    expect.post[CALLEE1].storage[0x01_bytes32] = 0xdd_bytes32;
    expect.post[CALLEE2].storage[0x01_bytes32] = 0xdd_bytes32;
}

TEST_F(state_transition, return_data_after_large_memory_expansion)
{
    // The memory expands by 64 KiB after a call before its output is copied: by MSTORE, and then,
    // after another call, by RETURNDATACOPY itself. The return data must stay intact, also where
    // the callee's memory follows the caller's.
    static constexpr auto CALLEE = 0xca11ee_address;
    pre[CALLEE] = {.code = mstore(0, 0xc0ffee) + ret(0, 32)};
    tx.to = To;
    pre[To] = {
        .code = call(CALLEE).gas(10'000) + OP_POP + mstore(0x10000, 0) + returndatacopy(0, 0, 32) +
                sstore(1, mload(0)) + call(CALLEE).gas(10'000) + OP_POP +
                returndatacopy(0x20000, 0, 32) + sstore(2, mload(0x20000)),
    };

    expect.post[To].storage[0x01_bytes32] = 0xc0ffee_bytes32;
    expect.post[To].storage[0x02_bytes32] = 0xc0ffee_bytes32;
    expect.post[CALLEE].exists = true;
}

TEST_F(state_transition, osaka_call_depth_limit_unreachable)
{
    // EIP-7825 caps the transaction gas and the 63/64 rule leaves each frame a 64th less, so the
    // cheapest possible self-recursion runs out of gas at depth 494 and the 1024 limit is
    // unreachable. gas_used pins it: a frame stopped by the limit would keep the gas it forwarded.
    rev = Revision::OSAKA;
    tx.gas_limit = state::MAX_TX_GAS_LIMIT;
    block.gas_limit = tx.gas_limit;
    pre[Sender].balance = intx::uint256{tx.gas_limit} * tx.max_gas_price + 1;
    tx.to = To;
    pre[To] = {
        .code =
            delegatecall(OP_ADDRESS).gas(OP_GAS).input(push0(), push0()).output(push0(), push0())};

    expect.gas_used = 76'314;  // 21'000 intrinsic + 493 frames x 112 + 98 in the final frame
    expect.post[To].exists = true;
}
