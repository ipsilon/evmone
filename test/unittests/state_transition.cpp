// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2023 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "state_transition.hpp"
#include <evmone/vm.hpp>
#include <test/state/system_contracts.hpp>
#include <test/utils/mpt_hash.hpp>
#include <test/utils/statetest.hpp>
#include <test/utils/utils.hpp>
#include <filesystem>
#include <fstream>

namespace evmone::test
{
void state_transition::SetUpTestSuite()
{
    vm = create_vm();
    tracing_vm = create_vm();
    tracing_vm->add_tracer(create_instruction_tracer(std::clog));
    vm_ctx = create_vm_context();
}

void state_transition::TearDownTestSuite()
{
    vm = {};
    tracing_vm = {};
    vm_ctx = {};
}

void state_transition::SetUp()
{
    pre[tx.sender] = {.nonce = 1, .balance = tx.gas_limit * tx.max_gas_price + tx.value + 1};

    // Default expectation (coinbase is added later for valid txs only).
    expect.post[tx.sender].exists = true;
}

namespace
{
class TraceCapture
{
    std::streambuf* m_orig_rdbuf = nullptr;
    std::ostringstream m_trace_stream;

public:
    TraceCapture() { m_orig_rdbuf = std::clog.rdbuf(m_trace_stream.rdbuf()); }
    ~TraceCapture() { std::clog.rdbuf(m_orig_rdbuf); }
    [[maybe_unused]] std::string get_capture() const { return m_trace_stream.str(); }
};
}  // namespace

void state_transition::TearDown()
{
    // Validation:

    if (rev < Revision::LONDON)
    {
        ASSERT_EQ(block.base_fee, 0);
        ASSERT_EQ(tx.type, state::Transaction::Type::legacy);
    }
    if (tx.type == state::Transaction::Type::legacy)
    {
        ASSERT_EQ(tx.max_gas_price, tx.max_priority_gas_price);
    }

    validate_state(pre, rev);

    // Execution:

    auto state = pre;
    const auto trace = !expect.trace.empty();
    auto& selected_vm = trace ? *tracing_vm : *vm;

    /// Optionally enable trace capturing in form of a RAII object.
    std::optional<TraceCapture> trace_capture;
    if (trace)
        trace_capture.emplace();

    // After Prague, get_blob_params will not work like that without a blob schedule.
    // TODO: add a blob schedule to use with state_transition tests, should they be added.
    const auto res = test::transition(state, block, block_hashes, tx, rev, selected_vm, *vm_ctx,
        block.gas_limit, block.gas_limit,
        static_cast<int64_t>(state::max_blob_gas_per_block(get_blob_params(rev))));
    test::finalize(state, rev, block.coinbase, block_reward, block.ommers, block.withdrawals);
    const auto& post = state;

    if (const auto expected_error = make_error_code(expect.tx_error))
    {
        ASSERT_TRUE(holds_alternative<std::error_code>(res))
            << "tx expected to be invalid with error: " << expected_error.message();
        const auto tx_error = std::get<std::error_code>(res);
        EXPECT_EQ(tx_error, expected_error)
            << tx_error.message() << " vs " << expected_error.message();

        EXPECT_EQ(post, pre) << "failed transaction has modified the state";
    }
    else
    {
        ASSERT_TRUE(holds_alternative<TransactionReceipt>(res))
            << std::get<std::error_code>(res).message();
        const auto& receipt = std::get<TransactionReceipt>(res);

        EXPECT_EQ(receipt.status, expect.status);
        if (expect.output.has_value())
        {
            EXPECT_EQ(hex(receipt.output), hex(*expect.output));
        }
        if (expect.gas_used.has_value())
        {
            EXPECT_EQ(receipt.gas_used, *expect.gas_used);
        }
        if (expect.block_gas_used.has_value())
        {
            EXPECT_EQ(receipt.block_gas_used, *expect.block_gas_used);
        }
        if (expect.logs.has_value())
        {
            ASSERT_EQ(receipt.logs.size(), expect.logs->size()) << "unexpected number of logs";
            for (size_t i = 0; i < expect.logs->size(); ++i)
            {
                EXPECT_EQ(receipt.logs[i].addr, (*expect.logs)[i].addr) << "log " << i << " addr";
                EXPECT_EQ(receipt.logs[i].data, (*expect.logs)[i].data) << "log " << i << " data";
                EXPECT_EQ(receipt.logs[i].topics, (*expect.logs)[i].topics)
                    << "log " << i << " topics";
            }
        }
        if (expect.state_gas.has_value())
        {
            EXPECT_EQ(receipt.state_gas_used, *expect.state_gas);
        }
        if (expect.code_deposit_gas.has_value())
        {
            EXPECT_EQ(receipt.code_deposit_gas, *expect.code_deposit_gas);
        }

        const auto& diff = receipt.state_diff;
        for (const auto& [addr, expected_acc] : expect.post)
        {
            if (!expected_acc.in_diff.has_value())
                continue;
            const auto present =
                std::ranges::find(diff.deleted_accounts, addr) != diff.deleted_accounts.end() ||
                std::ranges::find(diff.modified_accounts, addr, &StateDiff::Entry::addr) !=
                    diff.modified_accounts.end();
            EXPECT_EQ(present, *expected_acc.in_diff)
                << addr
                << (present ? ": unexpectedly in the state diff" : ": missing from the state diff");
        }

        // Update default expectations - valid transaction means coinbase exists unless explicitly
        // requested otherwise
        if (!expect.post.contains(Coinbase))
            expect.post[Coinbase].exists = true;
    }

    if (trace)
    {
        if (expect.trace.starts_with('\n'))  // It's easier to define expected trace with \n.
            expect.trace.remove_prefix(1);
        EXPECT_EQ(trace_capture->get_capture(), expect.trace);
    }

    for (const auto& [addr, expected_acc] : expect.post)
    {
        const auto ait = post.find(addr);
        if (ait == post.end())
        {
            EXPECT_FALSE(expected_acc.exists) << addr << ": should not exist";
            continue;
        }
        EXPECT_TRUE(expected_acc.exists) << addr << ": should exist";

        const auto& acc = ait->second;
        if (expected_acc.nonce.has_value())
        {
            EXPECT_EQ(acc.nonce, *expected_acc.nonce) << addr << ": wrong nonce";
        }
        if (expected_acc.balance.has_value())
        {
            EXPECT_EQ(acc.balance, *expected_acc.balance)
                << addr << ": balance " << to_string(acc.balance) << " vs "
                << to_string(*expected_acc.balance);
        }
        if (expected_acc.code.has_value())
        {
            EXPECT_EQ(acc.code, *expected_acc.code) << addr << ": wrong code";
        }
        for (const auto& [key, expected_value] : expected_acc.storage)
        {
            // Lookup storage values. Map non-existing ones to 0.
            const auto sit = acc.storage.find(key);
            const auto& value = sit != acc.storage.end() ? sit->second : Bytes32{};
            EXPECT_EQ(value, expected_value) << addr << ": wrong storage " << key;
        }
        for (const auto& [key, value] : acc.storage)
        {
            // Find unexpected storage keys. This will also report entries with value 0.
            EXPECT_TRUE(expected_acc.storage.contains(key))
                << addr << ": unexpected storage " << key << "=" << value;
        }
    }

    for (const auto& [addr, _] : post)
    {
        EXPECT_TRUE(expect.post.contains(addr)) << addr << ": should not exist";
    }

    if (expect.state_hash)
    {
        EXPECT_EQ(mpt_hash(post), *expect.state_hash);
    }

    if (!export_file_path.empty())
        export_state_test(res, post);
}

void state_transition::export_state_test(
    const std::variant<TransactionReceipt, std::error_code>& res, const TestState& post)
{
    const auto j = to_state_test(export_test_name, block, tx, pre, rev, res, post);
    std::ofstream{export_file_path} << std::setw(2) << j;
}

Log state_transition::transfer_log(
    const Address& sender, const Address& recipient, const intx::uint256& amount)
{
    static constexpr std::string_view EVENT = "Transfer(address,address,uint256)";
    static const auto topic =
        keccak256({reinterpret_cast<const uint8_t*>(EVENT.data()), EVENT.size()});
    return {SYSTEM_ADDRESS, bytes{intx::be::store<uint256be>(amount)},
        {topic, pad_to_bytes32(sender), pad_to_bytes32(recipient)}};
}
}  // namespace evmone::test
