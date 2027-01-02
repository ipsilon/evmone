// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2023 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "exportable_fixture.hpp"
#include <evmone/evmone.hpp>
#include <test/state/errors.hpp>
#include <test/state/host.hpp>
#include <test/utils/test_state.hpp>

namespace evmone::test
{
using namespace evmone;
using namespace evmone::state;

/// Fixture to defining test cases in form similar to JSON State Tests.
///
/// It takes the "pre" state and produces "post" state by applying the defined "tx" transaction.
/// Then expectations declared in "except" are checked in the "post" state.
class state_transition : public ExportableFixture
{
protected:
    /// The default sender address of the test transaction.
    /// Private key: 0x2b1263d2b.
    static constexpr auto Sender = 0xe100713FC15400D1e94096a545879E7c6407001e_address;

    /// The secret (private) key of the Sender address.
    static constexpr auto SenderSecretKey =
        0x00000000000000000000000000000000000000000000000000000002b1263d2b_bytes32;

    /// The default destination address of the test transaction.
    static constexpr auto To = 0xc0de_address;

    /// A second signing account, for tests needing a signature that is not the Sender's
    /// (e.g. an EIP-7702 authority).
    /// Private key: 0xa5.
    static constexpr auto AUTHORITY = 0x1d694d5ad94f32132ff5c14c901d3ddbee90a550_address;

    static constexpr auto Coinbase = 0xc014bace_address;

    static inline VMPtr vm;
    static inline VMPtr tracing_vm;
    static inline VMContextPtr vm_ctx;

    struct ExpectedAccount
    {
        bool exists = true;

        /// Whether the account is expected to be mentioned in the transaction's state diff.
        std::optional<bool> in_diff;

        std::optional<uint64_t> nonce;
        std::optional<intx::uint256> balance;
        std::optional<bytes> code;
        std::unordered_map<Bytes32, Bytes32> storage;
    };

    struct Expectation
    {
        /// The transaction is invalid because of the given error.
        /// The rest of Expectation is ignored if the error is expected.
        ErrorCode tx_error = SUCCESS;

        /// The expected EVM status code of the transaction execution.
        evmc_status_code status = EVMC_SUCCESS;

        /// The expected output of the top-level call or creation.
        std::optional<bytes> output;

        /// The expected amount of gas used by the transaction.
        std::optional<int64_t> gas_used;

        /// The expected amount of gas counted against the block gas limit (EIP-7778).
        std::optional<int64_t> block_gas_used;

        /// The expected logs emitted by the transaction. When set, the receipt's logs must match
        /// exactly: count, address, data, topics, and order.
        std::optional<std::vector<Log>> logs;

        /// The expected state-gas component of the receipt (EIP-8037).
        std::optional<int64_t> state_gas;

        /// The expected gas charged for the code deposits.
        std::optional<int64_t> code_deposit_gas;

        /// The expected post-execution state.
        std::unordered_map<Address, ExpectedAccount> post;

        std::optional<Hash> state_hash;

        /// The expected EVM execution trace. If not empty transaction execution will be performed
        /// with tracing enabled and the output compared.
        std::string_view trace;
    };


    Revision rev = Revision::SHANGHAI;
    uint64_t block_reward = 0;
    BlockInfo block{
        .number = 1,  // Some EVMs don't like blocks with number 0.
        .gas_limit = 1'000'000,
        .coinbase = Coinbase,
        .base_fee = 999,
    };
    TestBlockHashes block_hashes;
    Transaction tx{
        // The default type corresponds to the default `rev` and majority of tests.
        .type = Transaction::Type::eip1559,
        .gas_limit = block.gas_limit,
        .max_gas_price = block.base_fee + 1,
        .max_priority_gas_price = block.base_fee + 1,
        .sender = Sender,
        .chain_id = 1,
        .nonce = 1,
    };
    TestState pre;
    Expectation expect;

    static void SetUpTestSuite();
    static void TearDownTestSuite();

    void SetUp() override;

    /// The test runner.
    void TearDown() override;

    /// Build the expected EIP-7708 Transfer log: {SYSTEM_ADDRESS, amount (32-byte big-endian),
    /// topics = [Transfer event topic, sender, recipient]}.
    static Log transfer_log(
        const Address& sender, const Address& recipient, const intx::uint256& amount);

    /// Exports the test in the JSON State Test format to ExportableFixture::export_out.
    void export_state_test(
        const std::variant<TransactionReceipt, std::error_code>& res, const TestState& post);
};

}  // namespace evmone::test
