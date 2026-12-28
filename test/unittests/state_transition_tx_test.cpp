// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2023 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "state_transition.hpp"
#include <evmone/constants.hpp>
#include <test/utils/bytecode.hpp>

using namespace evmone::literals;
using namespace evmone::test;

TEST_F(state_transition, tx_legacy)
{
    rev = Revision::ISTANBUL;
    block.base_fee = 0;  // should be 0 before London
    tx.type = Transaction::Type::legacy;
    tx.to = To;

    expect.post.at(Sender).nonce = pre[Sender].nonce + 1;
}

TEST_F(state_transition, tx_non_existing_sender)
{
    rev = Revision::BERLIN;
    block.base_fee = 0;  // should be 0 before London
    tx.type = Transaction::Type::legacy;
    tx.to = To;
    tx.max_gas_price = 0;
    tx.max_priority_gas_price = 0;
    tx.nonce = 0;
    pre.erase(Sender);

    expect.status = EVMC_SUCCESS;
    expect.post.at(Sender).nonce = 1;
    expect.post[Coinbase].exists = false;
}

TEST_F(state_transition, invalid_tx_non_existing_sender)
{
    rev = Revision::BERLIN;
    block.base_fee = 0;  // should be 0 before London
    tx.type = Transaction::Type::legacy;
    tx.to = To;
    tx.max_gas_price = 1;
    tx.max_priority_gas_price = 1;
    tx.nonce = 0;
    pre.erase(Sender);

    expect.tx_error = INSUFFICIENT_ACCOUNT_FUNDS;
    expect.post[Sender].exists = false;
}

TEST_F(state_transition, invalid_tx_wrong_chain_id)
{
    tx.to = To;
    tx.chain_id = 2;  // Mismatches the block chain id (1).
    expect.tx_error = INVALID_CHAIN_ID;
}

TEST_F(state_transition, invalid_tx_wrong_chain_id_legacy)
{
    tx.type = Transaction::Type::legacy;
    tx.to = To;
    tx.chain_id = 2;  // Mismatches the block chain id (1).
    tx.v = 35 + 2 * tx.chain_id;
    expect.tx_error = INVALID_CHAIN_ID;
}

TEST_F(state_transition, invalid_tx_legacy_protected_chain_id_0)
{
    // A legacy transaction signed for chain 0 (EIP-155) is bound to it like any other, unlike an
    // unprotected one. No EEST fixture signs for chain 0, which is why this is pinned here.
    tx.type = Transaction::Type::legacy;
    tx.to = To;
    tx.chain_id = 0;
    tx.v = 35;
    expect.tx_error = INVALID_CHAIN_ID;
}

TEST_F(state_transition, tx_legacy_unprotected_chain_id)
{
    rev = Revision::ISTANBUL;
    block.base_fee = 0;  // should be 0 before London
    tx.type = Transaction::Type::legacy;
    tx.to = To;
    tx.chain_id = 0;  // Unprotected legacy tx is valid on any chain (pre-EIP-155).

    expect.post.at(Sender).nonce = pre[Sender].nonce + 1;
}

TEST_F(state_transition, tx_blob_gas_price)
{
    rev = Revision::CANCUN;
    tx.type = Transaction::Type::blob;
    tx.to = To;
    tx.gas_limit = 25000;
    tx.max_gas_price = block.base_fee;  // minimal gas price to make it
    tx.max_priority_gas_price = 0;
    tx.nonce = 1;
    tx.blob_hashes.emplace_back(
        0x0100000000000000000000000000000000000000000000000000000000000000_bytes32);
    tx.max_blob_gas_price = 1;

    block.excess_blob_gas = 0;
    block.blob_base_fee = 1;
    block.blob_gas_used = 786432;

    pre[tx.sender].balance = GAS_PER_BLOB + tx.gas_limit * tx.max_gas_price;

    expect.post[Coinbase].exists = false;  // all gas is burned, Coinbase gets nothing
    expect.status = EVMC_SUCCESS;
}

TEST_F(state_transition, invalid_tx_blob_max_fee_overflow)
{
    // With one blob, GAS_PER_BLOB * max_blob_gas_price is 2^17 * 2^239 = 2^256, which wraps to 0
    // in uint256 and would make the blob fee vanish from the affordability check.
    rev = Revision::CANCUN;
    tx.type = Transaction::Type::blob;
    tx.to = To;
    tx.gas_limit = 25000;
    tx.max_gas_price = block.base_fee;
    tx.max_priority_gas_price = 0;
    tx.nonce = 1;
    tx.blob_hashes.emplace_back(
        0x0100000000000000000000000000000000000000000000000000000000000000_bytes32);
    tx.max_blob_gas_price = intx::uint256{1} << 239;

    block.excess_blob_gas = 0;
    block.blob_base_fee = 1;
    block.blob_gas_used = 786432;

    pre[tx.sender].balance = tx.gas_limit * tx.max_gas_price;

    expect.tx_error = INSUFFICIENT_ACCOUNT_FUNDS;
}

TEST_F(state_transition, empty_coinbase_fee_0_sd)
{
    rev = Revision::SPURIOUS_DRAGON;
    block_reward = 0;
    block.base_fee = 0;  // should be 0 before London
    tx.type = Transaction::Type::legacy;
    tx.to = To;
    tx.max_gas_price = 0;
    tx.max_priority_gas_price = 0;
    pre[Coinbase] = {};
    expect.post[To].exists = false;
    expect.post[Coinbase].exists = false;
}

TEST_F(state_transition, empty_coinbase_fee_0_tw)
{
    rev = Revision::TANGERINE_WHISTLE;
    block_reward = 0;
    block.base_fee = 0;  // should be 0 before London
    tx.type = Transaction::Type::legacy;
    tx.to = To;
    tx.max_gas_price = 0;
    tx.max_priority_gas_price = 0;
    pre[Coinbase] = {};
    expect.post[To].exists = true;
    expect.post[Coinbase].balance = 0;
}

TEST_F(state_transition, access_list_storage)
{
    tx.to = To;
    tx.access_list = {{To, {0x01_bytes32}}};

    pre[To] = {.storage = {{0x01_bytes32, 0x01_bytes32}}, .code = sstore(2, sload(1))};

    expect.post[To].storage[0x01_bytes32] = 0x01_bytes32;
    expect.post[To].storage[0x02_bytes32] = 0x01_bytes32;
    expect.gas_used = 47506;  // Without access list: 45206
}

TEST_F(state_transition, tx_data_min_cost_exec_0)
{
    // In this test we bump the gas used to MIN_GAS by EIP-7623. Execution gas is 0.
    rev = Revision::PRAGUE;
    tx.to = To;
    tx.data = "0001"_hex;
    static constexpr auto MIN_GAS = 40 + 10;

    expect.gas_used = 21000 + MIN_GAS;
}

TEST_F(state_transition, tx_data_min_cost_exec_50)
{
    // In this test the MIN_GAS by EIP-7623 is equal to the execution gas (50).
    rev = Revision::PRAGUE;
    tx.to = To;
    tx.data = "0001"_hex;
    static constexpr auto DATA_GAS = 16 + 4;
    static constexpr auto MIN_GAS = 40 + 10;

    pre[To] = {.code = (MIN_GAS - DATA_GAS) * OP_JUMPDEST};
    expect.gas_used = 21000 + MIN_GAS;
    expect.post[To].exists = true;
}

TEST_F(state_transition, tx_data_min_cost_exec_51)
{
    // In this test the execution gas (51) is above the MIN_GAS by EIP-7623.
    rev = Revision::PRAGUE;
    tx.to = To;
    tx.data = "0001"_hex;
    static constexpr auto DATA_GAS = 16 + 4;
    static constexpr auto MIN_GAS = 40 + 10;

    pre[To] = {.code = (MIN_GAS - DATA_GAS + 1) * OP_JUMPDEST};
    expect.gas_used = 21000 + MIN_GAS + 1;
    expect.post[To].exists = true;
}

TEST_F(state_transition, tx_data_floor_amsterdam_exec_0)
{
    // EIP-7976: the floor is 64 gas per calldata byte. Execution gas is 0.
    rev = Revision::AMSTERDAM;
    tx.to = To;
    tx.data = "0001"_hex;
    static constexpr auto MIN_GAS = 64 * 2;

    expect.gas_used = 15000 + MIN_GAS;
}

TEST_F(state_transition, tx_data_floor_amsterdam_exec_below_floor)
{
    // EIP-7976: standard cost (intrinsic data + execution) is 1 below the floor.
    rev = Revision::AMSTERDAM;
    tx.to = To;
    tx.data = "0001"_hex;
    static constexpr auto DATA_GAS = 16 + 4;
    static constexpr auto MIN_GAS = 64 * 2;

    pre[To] = {.code = (MIN_GAS - DATA_GAS - 1) * OP_JUMPDEST};
    expect.gas_used = 15000 + MIN_GAS;
    expect.post[To].exists = true;
}

TEST_F(state_transition, tx_data_floor_amsterdam_exec_at_floor)
{
    // EIP-7976: standard cost (intrinsic data + execution) equals the floor.
    rev = Revision::AMSTERDAM;
    tx.to = To;
    tx.data = "0001"_hex;
    static constexpr auto DATA_GAS = 16 + 4;
    static constexpr auto MIN_GAS = 64 * 2;

    pre[To] = {.code = (MIN_GAS - DATA_GAS) * OP_JUMPDEST};
    expect.gas_used = 15000 + MIN_GAS;
    expect.post[To].exists = true;
}

TEST_F(state_transition, tx_data_floor_amsterdam_exec_above_floor)
{
    // EIP-7976: standard cost (intrinsic data + execution) is 1 above the floor.
    rev = Revision::AMSTERDAM;
    tx.to = To;
    tx.data = "0001"_hex;
    static constexpr auto DATA_GAS = 16 + 4;
    static constexpr auto MIN_GAS = 64 * 2;

    pre[To] = {.code = (MIN_GAS - DATA_GAS + 1) * OP_JUMPDEST};
    expect.gas_used = 15000 + MIN_GAS + 1;
    expect.post[To].exists = true;
}

TEST_F(state_transition, tx_data_floor_amsterdam_zero_bytes)
{
    // EIP-7976: zero bytes pay the same 64-gas floor as nonzero bytes.
    rev = Revision::AMSTERDAM;
    tx.to = To;
    tx.data = "0000"_hex;
    static constexpr auto MIN_GAS = 64 * 2;

    expect.gas_used = 15000 + MIN_GAS;
}

TEST_F(state_transition, tx_data_floor_osaka_uses_eip7623)
{
    // EIP-7976 is not yet active in Osaka; the EIP-7623 floor (10 gas per token) still applies.
    rev = Revision::OSAKA;
    tx.to = To;
    tx.data = "0001"_hex;  // tokens = 4 (nonzero) + 1 (zero) = 5
    static constexpr auto MIN_GAS = 10 * 5;

    expect.gas_used = 21000 + MIN_GAS;
}

TEST_F(state_transition, access_list_cost_amsterdam)
{
    // EIP-7981: 1280 gas (64*20) per address, 2048 gas (64*32) per storage key.
    // EIP-8038: the per-entry prices become 2900 and 2000.
    rev = Revision::AMSTERDAM;
    tx.to = To;
    tx.access_list = {{To, {0x01_bytes32}}};
    // intrinsic = 15000 + 2900 + 2000 + 1280 + 2048 = 23228
    expect.gas_used = 23228;
}

TEST_F(state_transition, access_list_cost_osaka_unchanged)
{
    // EIP-7981 is inactive before Amsterdam.
    rev = Revision::OSAKA;
    tx.to = To;
    tx.access_list = {{To, {0x01_bytes32}}};
    // intrinsic = 21000 + 2400 + 1900 = 25300
    expect.gas_used = 25300;
}

TEST_F(state_transition, access_list_precompile_with_storage_keys)
{
    // An access list may name a precompile with storage keys (EIP-2930). Intrinsic gas is charged
    // for both, though access_account() creates no state entry and the key warming is skipped.
    rev = Revision::OSAKA;
    tx.to = To;
    tx.access_list = {{0x01_address, {0x01_bytes32}}};
    // intrinsic = 21000 + 2400 + 1900 = 25300
    expect.gas_used = 25300;
}

TEST_F(state_transition, access_list_floor_amsterdam)
{
    // EIP-7981: access-list bytes count toward the floor.
    rev = Revision::AMSTERDAM;
    tx.to = To;
    tx.data = bytes(100, 0x00);
    tx.access_list = {{To, {}}};
    // intrinsic = 15000 + 100*4 + 2900 + 1280 = 19580
    // floor     = 15000 + 64*(100 + 20)       = 22680  (dominates)
    expect.gas_used = 22680;
}

TEST_F(state_transition, invalid_access_list_amsterdam_gas_limit_below_floor)
{
    // EIP-7981: gas limit must cover the floor (22680) — the intrinsic cost (19580) is not enough.
    rev = Revision::AMSTERDAM;
    tx.to = To;
    tx.data = bytes(100, 0x00);
    tx.access_list = {{To, {}}};
    tx.gas_limit = 22679;
    expect.tx_error = INTRINSIC_GAS_TOO_LOW;
}

TEST_F(state_transition, tx_at_sender_nonce_max_minus_1_call)
{
    // Regression: a top-level CALL tx must execute normally when the sender nonce is MAX_NONCE - 1
    // (2^64-2). Only nonce == MAX_NONCE (2^64-1) is invalid per EIP-2681.
    tx.to = To;
    pre[Sender].nonce = MAX_NONCE - 1;
    tx.nonce = MAX_NONCE - 1;

    expect.status = EVMC_SUCCESS;
    expect.post.at(Sender).nonce = MAX_NONCE;
}

TEST_F(state_transition, tx_at_sender_nonce_max_minus_1_create)
{
    // Regression: a top-level CREATE tx must execute normally when the sender nonce is
    // MAX_NONCE - 1 (2^64-2). Only nonce == MAX_NONCE (2^64-1) is invalid per EIP-2681.
    pre[Sender].nonce = MAX_NONCE - 1;
    tx.nonce = MAX_NONCE - 1;

    expect.status = EVMC_SUCCESS;
    expect.post.at(Sender).nonce = MAX_NONCE;
    expect.post[compute_create_address(Sender, MAX_NONCE - 1)] = {.nonce = 1, .code = bytes{}};
}

TEST_F(state_transition, tx_emits_log)
{
    // Smoke test for the `expect.logs` mechanism: assert a log with data and a topic from LOG1.
    static constexpr auto TOPIC = 0xaa_bytes32;
    tx.to = To;
    // Store 0xaabbccdd at mem[28..31], then LOG1(offset=28, size=4, TOPIC) over those bytes.
    pre[To] = {.code = mstore(0, 0xaabbccdd) + push(TOPIC) + push(4) + push(28) + OP_LOG1};

    expect.post[To] = {};  // the contract survives (has code).
    expect.logs = {Log{To, bytes{0xaa, 0xbb, 0xcc, 0xdd}, {TOPIC}}};
}

TEST_F(state_transition, eip7708_transfer_log_tx_value)
{
    // Top level transaction with value emits log (EIP-7708).
    rev = Revision::AMSTERDAM;
    tx.to = To;
    tx.value = 0x12345;
    pre[Sender].balance += 0x12345;

    expect.post[To].balance = 0x12345;
    expect.logs = {transfer_log(Sender, To, 0x12345)};
}

TEST_F(state_transition, tx_output_return)
{
    tx.to = To;
    pre[To] = {.code = mstore(0, 0xaabb) + ret(30, 2)};

    expect.output = "aabb"_hex;
    expect.post[To].exists = true;
}

TEST_F(state_transition, tx_output_revert)
{
    tx.to = To;
    pre[To] = {.code = mstore(0, 0xaabb) + revert(30, 2)};

    expect.status = EVMC_REVERT;
    expect.output = "aabb"_hex;
    expect.post[To].exists = true;
}

TEST_F(state_transition, tx_output_precompile)
{
    tx.to = 0x04_address;  // The identity precompile.
    tx.data = "aabb"_hex;

    expect.output = "aabb"_hex;
}

TEST_F(state_transition, tx_output_create)
{
    tx.data = mstore(0, 0xaabb) + ret(30, 2);

    expect.output = bytes{};  // Not the deployed code.
    expect.post[compute_create_address(Sender, tx.nonce)].code = "aabb"_hex;
}

TEST_F(state_transition, tx_output_create_revert)
{
    tx.data = mstore(0, 0xaabb) + revert(30, 2);

    expect.status = EVMC_REVERT;
    expect.output = "aabb"_hex;
}
