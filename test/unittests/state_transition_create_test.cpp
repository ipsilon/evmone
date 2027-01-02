// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2023 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "../utils/bytecode.hpp"
#include "state_transition.hpp"
#include <evmone/constants.hpp>

using namespace evmone::literals;
using namespace evmone::test;

TEST_F(state_transition, create2_factory)
{
    const auto factory_code =
        calldatacopy(0, 0, calldatasize()) + create2().input(0, calldatasize());
    const auto initcode = mstore8(0, push(0xFE)) + ret(0, 1);

    tx.to = To;
    tx.data = initcode;
    pre[*tx.to] = {.nonce = 1, .code = factory_code};

    const auto create_address = compute_create2_address(*tx.to, {}, initcode);
    expect.post[*tx.to].nonce = pre[*tx.to].nonce + 1;  // CREATE caller's nonce must be bumped
    expect.post[create_address].code = bytes{0xFE};
}

TEST_F(state_transition, create_tx_empty)
{
    // The default transaction without "to" address is a create transaction.

    expect.post[compute_create_address(Sender, pre[Sender].nonce)] = {.nonce = 1, .code = bytes{}};

    // Example of checking the expected the post state MPT root hash.
    expect.state_hash = 0x8ae438f7a4a14dbc25410dfaa12e95e7b36f311ab904b4358c3b544e06df4c50_hash;
}

TEST_F(state_transition, create_tx)
{
    tx.data = mstore8(0, push(0xFE)) + ret(0, 1);

    const auto create_address = compute_create_address(Sender, pre[Sender].nonce);
    expect.post[create_address].code = bytes{0xFE};
}

TEST_F(state_transition, create_tx_failure)
{
    static constexpr auto create_address = 0x3442a1dec1e72f337007125aa67221498cdd759d_address;

    tx.data = bytecode{} + OP_INVALID;

    expect.status = EVMC_INVALID_INSTRUCTION;
    expect.post[create_address].exists = false;
}

TEST_F(state_transition, create2_max_nonce)
{
    tx.to = To;
    pre[*tx.to] = {.nonce = ~uint64_t{0}, .code = create2()};

    expect.post[*tx.to].nonce = pre[*tx.to].nonce;  // Nonce is unchanged.
}

TEST_F(state_transition, code_deployment_out_of_gas_tw)
{
    rev = Revision::TANGERINE_WHISTLE;  // 63/64 gas rule enabled
    block.base_fee = 0;
    const auto initcode = ret(0, 5000);  // create contract with a lot of zeros, deploy cost 1M

    tx.type = Transaction::Type::legacy;
    tx.to = To;
    tx.gas_limit = 1000000;
    pre[To] = {.code = mstore(0, push(initcode)) +
                       sstore(0, create().input(32 - initcode.size(), initcode.size()))};

    expect.post[To].storage[0x00_bytes32] = 0x00_bytes32;
}

TEST_F(state_transition, code_deployment_out_of_gas_f)
{
    rev = Revision::FRONTIER;
    block.base_fee = 0;
    const auto initcode = ret(0, 1000);  // create contract with a lot of zeros

    tx.type = Transaction::Type::legacy;
    tx.to = To;
    tx.gas_limit = 100000;
    pre[To] = {.code = mstore(0, push(initcode)) +
                       sstore(0, create().input(32 - initcode.size(), initcode.size()))};

    const auto created = compute_create_address(To, pre[To].nonce);
    expect.post[created].code = bytes{};  // code deployment failure creates empty account
    expect.post[created].nonce = 0;
    expect.post[To].storage[0x00_bytes32] = pad_to_bytes32(created);  // address of created empty
}

TEST_F(state_transition, code_deployment_out_of_gas_storage_tw)
{
    rev = Revision::TANGERINE_WHISTLE;  // 63/64 gas rule enabled
    block.base_fee = 0;
    const auto initcode = sstore(0, 1)     // set storage
                          + ret(0, 5000);  // create contract with a lot of zeros

    tx.type = Transaction::Type::legacy;
    tx.to = To;
    tx.gas_limit = 1000000;
    pre[To] = {.code = mstore(0, push(initcode)) +
                       sstore(0, create().input(32 - initcode.size(), initcode.size()))};

    expect.post[To].storage[0x00_bytes32] = 0x00_bytes32;
}

TEST_F(state_transition, code_deployment_out_of_gas_storage_f)
{
    rev = Revision::FRONTIER;
    block.base_fee = 0;
    const auto initcode = sstore(0, 1)     // set storage
                          + ret(0, 1000);  // create contract with a lot of zeros

    tx.type = Transaction::Type::legacy;
    tx.to = To;
    tx.gas_limit = 100000;
    pre[To] = {.code = mstore(0, push(initcode)) +
                       sstore(0, create().input(32 - initcode.size(), initcode.size()))};

    expect.post[To].exists = true;
    const auto created = compute_create_address(To, pre[To].nonce);
    expect.post[created].code = bytes{};  // code deployment failure creates empty account
    expect.post[created].nonce = 0;
    expect.post[created].storage[0x00_bytes32] = 0x01_bytes32;  // storage stays
    expect.post[To].storage[0x00_bytes32] = pad_to_bytes32(created);
    expect.gas_used = 93134;
}

TEST_F(state_transition, code_deployment_out_of_gas_refund_tw)
{
    rev = Revision::TANGERINE_WHISTLE;  // 63/64 gas rule enabled
    block.base_fee = 0;
    const auto initcode = sstore(0, 1)     // set storage
                          + sstore(0, 0)   // gas refund
                          + ret(0, 5000);  // create contract with a lot of zeros

    tx.type = Transaction::Type::legacy;
    tx.to = To;
    tx.gas_limit = 1000000;
    pre[To] = {.code = mstore(0, push(initcode)) +
                       sstore(0, create().input(32 - initcode.size(), initcode.size()))};

    expect.post[To].storage[0x00_bytes32] = 0x00_bytes32;
    expect.gas_used = 990207;
}

TEST_F(state_transition, code_deployment_out_of_gas_refund_f)
{
    rev = Revision::FRONTIER;
    block.base_fee = 0;
    const auto initcode = sstore(0, 1)     // set storage
                          + sstore(0, 0)   // gas refund
                          + ret(0, 1000);  // create contract with a lot of zeros

    tx.type = Transaction::Type::legacy;
    tx.to = To;
    tx.gas_limit = 100000;
    pre[To] = {.code = mstore(0, push(initcode)) +
                       sstore(0, create().input(32 - initcode.size(), initcode.size()))};

    expect.post[To].exists = true;
    const auto created = compute_create_address(To, pre[To].nonce);
    expect.post[created].code = bytes{};  // code deployment failure creates empty account
    expect.post[created].nonce = 0;
    expect.post[created].storage[0x00_bytes32] = 0x00_bytes32;
    expect.post[To].storage[0x00_bytes32] = pad_to_bytes32(created);
    expect.gas_used = 83140;
}

TEST_F(state_transition, create_tx_collision)
{
    static constexpr auto CREATED = 0x3442a1dec1e72f337007125aa67221498cdd759d_address;

    pre[CREATED] = {.nonce = 2};

    expect.status = EVMC_FAILURE;
    expect.post[CREATED].nonce = 2;
}

TEST_F(state_transition, create_tx_collision_storage)
{
    rev = Revision::LONDON;

    // Test create address collision with an account only having storage (EIP-7610).
    const auto created = compute_create_address(Sender, pre[Sender].nonce);
    pre[created] = {.storage = {{0x00_bytes32, 0x01_bytes32}}};

    expect.status = EVMC_FAILURE;
    expect.post[created].storage[0x00_bytes32] = 0x01_bytes32;
}

TEST_F(state_transition, create_collision)
{
    static constexpr auto CREATED = 0x8bbc3514477d75ec797bbe4e19d7961660bb849c_address;

    tx.to = To;
    pre[*tx.to] = {.code = create()};
    pre[CREATED] = {.nonce = 2};

    expect.post[*tx.to].nonce = pre[*tx.to].nonce + 1;
    expect.post[CREATED].nonce = pre[CREATED].nonce;
}

TEST_F(state_transition, create_collision_storage)
{
    rev = Revision::LONDON;

    // Test create address collision with an account only having storage (EIP-7610).
    tx.to = To;
    pre[To] = {.code = sstore(0, create())};
    const auto created = compute_create_address(To, pre[To].nonce);
    pre[created] = {.storage = {{0x00_bytes32, 0x01_bytes32}}};

    expect.post[To].nonce = pre[To].nonce + 1;
    expect.post[To].storage[0x00_bytes32] = 0x00_bytes32;
    expect.post[created].storage[0x00_bytes32] = 0x01_bytes32;
}

TEST_F(state_transition, create_collision_revert)
{
    static constexpr auto CREATED = 0x8bbc3514477d75ec797bbe4e19d7961660bb849c_address;

    tx.to = To;
    pre[*tx.to] = {.code = create() + OP_INVALID};
    pre[CREATED] = {.nonce = 2};

    expect.status = EVMC_INVALID_INSTRUCTION;
    expect.post[*tx.to].nonce = pre[*tx.to].nonce;
    expect.post[CREATED].nonce = pre[CREATED].nonce;
}

TEST_F(state_transition, create_prefunded_revert)
{
    static constexpr auto CREATED = 0x8bbc3514477d75ec797bbe4e19d7961660bb849c_address;

    tx.to = To;
    pre[*tx.to] = {.code = create() + OP_INVALID};
    pre[CREATED] = {.balance = 2};

    expect.status = EVMC_INVALID_INSTRUCTION;
    expect.post[*tx.to].nonce = pre[*tx.to].nonce;
    expect.post[CREATED].nonce = pre[CREATED].nonce;
}

TEST_F(state_transition, create_revert)
{
    static constexpr auto CREATED = 0x8bbc3514477d75ec797bbe4e19d7961660bb849c_address;

    tx.to = To;
    pre[*tx.to] = {.code = create() + OP_INVALID};

    expect.status = EVMC_INVALID_INSTRUCTION;
    expect.post[*tx.to].nonce = pre[*tx.to].nonce;
    expect.post[CREATED].exists = false;
}

TEST_F(state_transition, create2_prefunded_revert_storage_no_leak)
{
    // Prefunded CREATE2 (create-over-existing path): the init writes storage, the create is
    // reverted, then a second CREATE2 at the same address must read slot 0 back as zero.
    // TODO: migrate to EEST -- extend test_create2_succeeds_after_reverted_create2 to read storage.
    static constexpr auto Creator = 0xcc_address;
    static constexpr auto Reverter = 0xbb_address;

    // Init: copy slot 0 to slot 1 (leak detector), write slot 0, deploy 1-byte runtime.
    const auto initcode = sstore(1, sload(0)) + sstore(0, 0x99) + ret(0, 1);
    const auto creator_code =
        mstore(0, push(initcode)) + create2().input(32 - initcode.size(), initcode.size());

    tx.to = To;
    // First attempt reverts (via the reverter sub-call), the second deploys directly.
    pre[To] = {.code = call(Reverter).gas(0xffffff) + call(Creator).gas(0xffffff)};
    pre[Reverter] = {.code = call(Creator).gas(0xffffff) + revert(0, 0)};
    pre[Creator] = {.code = creator_code};

    const auto created = compute_create2_address(Creator, {}, initcode);
    pre[created] = {.balance = 1};  // prefunded -> create-over-existing path

    expect.post[To].exists = true;
    expect.post[Reverter].exists = true;
    expect.post[Creator].exists = true;
    expect.post[created].balance = 1;                           // prefunded balance preserved
    expect.post[created].nonce = 1;                             // post-SD created contract
    expect.post[created].code = bytes{0x00};                    // second CREATE2 deployed
    expect.post[created].storage[0x00_bytes32] = 0x99_bytes32;  // second attempt's own write
    expect.post[created].storage[0x01_bytes32] = 0x00_bytes32;  // slot 0 read back fresh: no leak
}

TEST_F(state_transition, create_revert_sd)
{
    rev = Revision::SPURIOUS_DRAGON;
    block.base_fee = 0;
    static constexpr auto CREATED = 0x8bbc3514477d75ec797bbe4e19d7961660bb849c_address;

    tx.type = Transaction::Type::legacy;
    tx.to = To;
    pre[*tx.to] = {.code = create() + OP_INVALID};

    expect.status = EVMC_INVALID_INSTRUCTION;
    expect.post[*tx.to].nonce = pre[*tx.to].nonce;
    expect.post[CREATED].exists = false;
}

TEST_F(state_transition, create_revert_tw)
{
    rev = Revision::TANGERINE_WHISTLE;
    block.base_fee = 0;
    static constexpr auto CREATED = 0x8bbc3514477d75ec797bbe4e19d7961660bb849c_address;

    tx.type = Transaction::Type::legacy;
    tx.to = To;
    pre[*tx.to] = {.code = create() + OP_INVALID};

    expect.status = EVMC_INVALID_INSTRUCTION;
    expect.post[*tx.to].nonce = pre[*tx.to].nonce;
    expect.post[CREATED].exists = false;
}

TEST_F(state_transition, create_collision_empty_revert)
{
    static constexpr auto CREATED = 0x8bbc3514477d75ec797bbe4e19d7961660bb849c_address;

    tx.to = To;
    pre[*tx.to] = {.code = create() + OP_INVALID};
    pre[CREATED] = {};

    expect.status = EVMC_INVALID_INSTRUCTION;
    expect.post[*tx.to].nonce = pre[*tx.to].nonce;
    expect.post[CREATED].exists = true;
}

TEST_F(state_transition, create_collision_empty_revert_tw)
{
    rev = Revision::TANGERINE_WHISTLE;
    block.base_fee = 0;
    static constexpr auto CREATED = 0x8bbc3514477d75ec797bbe4e19d7961660bb849c_address;

    tx.type = Transaction::Type::legacy;
    tx.to = To;
    pre[*tx.to] = {.code = create() + OP_INVALID};
    pre[CREATED] = {};

    expect.status = EVMC_INVALID_INSTRUCTION;
    expect.post[*tx.to].nonce = pre[*tx.to].nonce;
    expect.post[CREATED].exists = true;
}

TEST_F(state_transition, touch_create_collision_empty_revert)
{
    static constexpr auto CREATED = 0x11f72042f0f1c9d8a1aeffc3680d0b41dd7769a7_address;
    static constexpr auto REVERT_PROXY = 0x94_address;

    tx.to = To;
    pre[*tx.to] = {.code = call(CREATED) + call(REVERT_PROXY).gas(0xffff)};
    pre[REVERT_PROXY] = {.code = create() + OP_INVALID};

    expect.post[*tx.to].nonce = pre[*tx.to].nonce;
    expect.post[CREATED].exists = false;
    expect.post[REVERT_PROXY].exists = true;
}

TEST_F(state_transition, touch_create_collision_empty_revert_tw)
{
    rev = Revision::TANGERINE_WHISTLE;
    block.base_fee = 0;
    static constexpr auto CREATED = 0x11f72042f0f1c9d8a1aeffc3680d0b41dd7769a7_address;
    static constexpr auto REVERT_PROXY = 0x94_address;

    tx.type = Transaction::Type::legacy;
    tx.to = To;
    pre[*tx.to] = {.code = call(CREATED) + call(REVERT_PROXY).gas(0xffff)};
    pre[REVERT_PROXY] = {.code = create() + OP_INVALID};

    expect.post[*tx.to].nonce = pre[*tx.to].nonce;
    expect.post[CREATED].exists = true;
    expect.post[REVERT_PROXY].exists = true;
}

TEST_F(state_transition, created_code_hash)
{
    const auto runtime_code = bytes{0xc0};
    ASSERT_EQ(runtime_code.size(), 1);
    const auto initcode = mstore8(0, push(runtime_code)) + ret(0, runtime_code.size());
    tx.to = To;
    pre[To] = {.code = mstore(0, push(initcode)) +
                       create().input(32 - initcode.size(), initcode.size()) +
                       sstore(0, bytecode{OP_EXTCODEHASH})};

    const auto created = compute_create_address(To, pre[To].nonce);
    expect.post[created].code = runtime_code;
    expect.post[To].storage[0x00_bytes32] = keccak256(runtime_code);
}

TEST_F(state_transition, create2_rollback_preserves_access_list_slot_warmth)
{
    // Rolling back the first CREATE2 must not cool the slots its address had warmed via the tx
    // access list, so the SSTORE in the second attempt still pays the warm price.
    rev = Revision::CANCUN;

    // Initcode reverts on zero CALLVALUE, otherwise stores and deploys nothing.
    const auto revert_path = revert(0, 0);
    const auto dest = 4 + revert_path.size();  // CALLVALUE + PUSH1 dest + JUMPI
    const auto initcode = bytecode{OP_CALLVALUE} + push(dest) + OP_JUMPI + revert_path +
                          OP_JUMPDEST + sstore(1, 1) + ret(0, 0);

    const auto off = 32 - initcode.size();
    tx.to = To;
    pre[To] = {.nonce = 1,
        .balance = 1,
        .code = mstore(0, push(initcode)) + create2().input(off, initcode.size()) + OP_POP +
                create2().value(1).input(off, initcode.size()) + OP_POP};

    const auto created = compute_create2_address(To, {}, initcode);
    tx.access_list = {{created, {0x01_bytes32}}};

    expect.post[To].nonce = pre[To].nonce + 2;
    expect.post[To].balance = 0;  // the endowment left the creator
    expect.post[created].nonce = 1;
    expect.post[created].balance = 1;
    expect.post[created].storage[0x01_bytes32] = 0x01_bytes32;
    expect.gas_used = 109405;  // Cooling the slot would add the 2100 cold surcharge.
}

TEST_F(state_transition, eip7954_create_tx_at_max_code_size)
{
    // Amsterdam raises the deployed code size limit from 0x6000 to 0x10000 (EIP-7954).
    // A create transaction deploying code of exactly the new limit succeeds.
    rev = Revision::AMSTERDAM;
    static constexpr auto code_size = 0x10000;  // MAX_CODE_SIZE_AMSTERDAM.
    tx.gas_limit = 110'000'000;  // Covers the ~100M code-deposit state gas (EIP-8037).
    block.gas_limit = tx.gas_limit;
    pre[Sender].balance = tx.gas_limit * tx.max_gas_price;
    tx.data = ret(0, code_size);  // Init code returns `code_size` zero bytes as the deployed code.

    const auto create_address = compute_create_address(Sender, pre[Sender].nonce);
    expect.post[create_address].code = bytes(code_size, 0x00);
}

TEST_F(state_transition, eip7954_create_tx_above_max_code_size)
{
    // Code one byte above the new 0x10000 limit is still rejected on Amsterdam (EIP-7954).
    rev = Revision::AMSTERDAM;
    static constexpr auto code_size = 0x10000 + 1;
    tx.gas_limit = 110'000'000;  // Enough to deposit the code, so only the limit can reject it.
    block.gas_limit = tx.gas_limit;
    pre[Sender].balance = tx.gas_limit * tx.max_gas_price;
    tx.data = ret(0, code_size);  // Init code returns code one byte over the limit.

    const auto create_address = compute_create_address(Sender, pre[Sender].nonce);
    expect.status = EVMC_FAILURE;
    expect.post[create_address].exists = false;
}

TEST_F(state_transition, code_deposit_gas_create_tx)
{
    tx.data = ret(0, 3);

    expect.code_deposit_gas = 3 * 200;
    expect.post[compute_create_address(Sender, tx.nonce)].code = bytes(3, 0);
}

TEST_F(state_transition, code_deposit_gas_no_creation)
{
    tx.to = To;
    pre[To] = {.code = ret(0, 3)};

    expect.code_deposit_gas = 0;
    expect.post[To].exists = true;
}

TEST_F(state_transition, code_deposit_gas_nested)
{
    // The init code creates another contract before it deploys its own code.
    const auto inner = ret(0, 5);
    tx.data = mstore(0, push(inner)) + create().input(32 - inner.size(), inner.size()) + ret(0, 3);

    const auto created = compute_create_address(Sender, tx.nonce);
    expect.code_deposit_gas = (5 + 3) * 200;
    expect.post[created].code = bytes(3, 0);
    expect.post[compute_create_address(created, 1)].code = bytes(5, 0);
}

TEST_F(state_transition, code_deposit_gas_reverted)
{
    // The creation succeeds, but the creator reverts.
    const auto initcode = ret(0, 3);
    tx.to = To;
    pre[To] = {.code = mstore(0, push(initcode)) +
                       create().input(32 - initcode.size(), initcode.size()) + revert(0, 0)};

    expect.status = EVMC_REVERT;
    expect.code_deposit_gas = 3 * 200;
    expect.post[To].exists = true;
    expect.post[compute_create_address(To, pre[To].nonce)].exists = false;
}

TEST_F(state_transition, code_deposit_gas_out_of_gas)
{
    tx.data = ret(0, 5000);  // The deposit costs all the gas of the transaction.

    expect.status = EVMC_FAILURE;
    expect.code_deposit_gas = 0;
}

TEST_F(state_transition, code_deposit_gas_out_of_gas_frontier)
{
    // The creation succeeds with empty code, and the deposit is not charged.
    rev = Revision::FRONTIER;
    block.base_fee = 0;
    tx.type = Transaction::Type::legacy;
    tx.data = ret(0, 5000);

    expect.code_deposit_gas = 0;
    expect.post[compute_create_address(Sender, tx.nonce)].code = bytes{};
}

TEST_F(state_transition, code_deposit_gas_invalid_prefix)
{
    tx.data = mstore8(0, push(0xEF)) + ret(0, 1);

    expect.status = EVMC_CONTRACT_VALIDATION_FAILURE;
    expect.code_deposit_gas = 0;
}

TEST_F(state_transition, code_deposit_gas_amsterdam)
{
    rev = Revision::AMSTERDAM;
    tx.data = ret(0, 33);

    // Only the state-gas (EIP-8037).
    expect.code_deposit_gas = 33 * COST_PER_STATE_BYTE;
    expect.post[compute_create_address(Sender, tx.nonce)].code = bytes(33, 0);
}

TEST_F(state_transition, code_deposit_gas_amsterdam_reverted)
{
    // One creation stays, then the called contract makes another one and reverts it.
    static constexpr auto REVERTER = 0x4e_address;
    rev = Revision::AMSTERDAM;
    const auto initcode = ret(0, 3);
    const auto create_code =
        mstore(0, push(initcode)) + create().input(32 - initcode.size(), initcode.size());
    tx.to = To;
    pre[To] = {.code = create_code + call(REVERTER).gas(OP_GAS)};
    pre[REVERTER] = {.code = create_code + revert(0, 0)};

    expect.code_deposit_gas = 3 * COST_PER_STATE_BYTE;
    expect.post[To].exists = true;
    expect.post[compute_create_address(To, pre[To].nonce)].code = bytes(3, 0);
    expect.post[REVERTER].exists = true;
    expect.post[compute_create_address(REVERTER, pre[REVERTER].nonce)].exists = false;
}
