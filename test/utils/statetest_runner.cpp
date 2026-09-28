// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2022 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include <test/utils/error_matching.hpp>
#include <test/utils/mpt_hash.hpp>
#include <test/utils/rlp.hpp>
#include <test/utils/rlp_encode.hpp>
#include <test/utils/statetest.hpp>
#include <test/utils/test_report.hpp>
#include <ostream>

namespace evmone::test
{
StateCaseResult execute_state_case(const StateTransitionTest& test, Revision rev,
    const state::BlockInfo& block, const StateTransitionTest::Case::Expectation& expected, VM& vm,
    VMContext& vm_ctx)
{
    StateCaseResult result;
    std::error_code error;
    if (expected.txbytes.has_value())
    {
        result.tx = state::decode_transaction(*expected.txbytes);
        if (!result.tx.has_value())
        {
            error = make_error_code(state::INVALID_ENCODING);
        }
        else
        {
            // Recover the signer, as a node does, instead of taking it from JSON.
            const auto sender = state::recover_sender(*result.tx, *expected.txbytes);
            if (sender.has_value())
                result.tx->sender = *sender;
            else
                error = make_error_code(state::INVALID_SIGNATURE);
        }
    }
    else
    {
        result.tx = test.multi_tx.get(expected.indexes);
    }

    auto state = test.pre_state;
    const auto blob_params = get_blob_params(rev, test.blob_schedule);
    result.result = error ? error :
                            transition(state, block, test.block_hashes, *result.tx, rev, vm, vm_ctx,
                                block.gas_limit, block.gas_limit,
                                static_cast<int64_t>(state::max_blob_gas_per_block(blob_params)));

    if (holds_alternative<state::TransactionReceipt>(result.result))
    {
        // If the transaction is valid, follow the state test convention and do minimal
        // block post-processing with the block reward of 0.
        finalize(state, rev, block.coinbase, 0, {}, {});
    }

    result.state_root = state::mpt_hash(state);
    const auto* const receipt = get_if<state::TransactionReceipt>(&result.result);
    result.logs_hash = receipt != nullptr ? logs_hash(receipt->logs) : logs_hash({});
    return result;
}

void run_state_test(const StateTransitionTest& test, VM& vm, VMContext& vm_ctx,
    const StateTestOptions& options, TestReport& report)
{
    report.start_case(test.name);
    for (const auto& [rev, cases, block] : test.cases)
    {
        validate_state(test.pre_state, rev);
        for (size_t case_index = 0; case_index != cases.size(); ++case_index)
        {
            const auto in_case = report.at(rev, '/', case_index);
            // if (rev != Revision::FRONTIER)
            //     continue;
            // if (case_index != 3)
            //     continue;

            const auto& expected = cases[case_index];
            const auto [tx, res, state_root, logs_hash] =
                execute_state_case(test, rev, block, expected, vm, vm_ctx);

            // Decoding is the inverse of encoding: what decoded must encode back exactly.
            if (expected.txbytes.has_value() && tx.has_value())
                report.check_eq("transaction re-encoding", rlp::encode(*tx), *expected.txbytes);

            if (options.trace_summary || options.state_diff)
            {
                auto& out = options.output;
                out << '{';
                if (holds_alternative<state::TransactionReceipt>(res))  // if tx valid
                {
                    const auto& r = get<state::TransactionReceipt>(res);
                    if (r.status == EVMC_SUCCESS)
                        out << R"("pass":true)";
                    else
                        out << R"("pass":false,"error":")" << r.status << '"';
                    out << R"(,"gasUsed":")" << hex0x(r.gas_used) << R"(",)";
                }
                out << R"("logsHash":")" << hex0x(logs_hash) << R"(",)";
                out << R"("stateRoot":")" << hex0x(state_root) << '"';
                if (options.state_diff)
                {
                    out << R"(,"stateDiff":)";
                    const auto& diff = holds_alternative<state::TransactionReceipt>(res) ?
                                           get<state::TransactionReceipt>(res).state_diff :
                                           state::StateDiff{};
                    out << to_json(diff).dump();
                }
                out << "}\n";
            }

            if (!expected.exception.empty())
            {
                if (holds_alternative<state::TransactionReceipt>(res))
                {
                    report.fail("transaction validity", "unexpected valid transaction");
                    return;
                }

                // The transaction must be rejected for the reason the fixture states, not merely
                // rejected: a wrong reason is a wrong implementation of the rule being tested.
                const auto& reason = get<std::error_code>(res);
                report.check(is_expected_tx_exception(reason, expected.exception),
                    "transaction rejection reason", reason, expected.exception);
            }
            else
            {
                if (!holds_alternative<state::TransactionReceipt>(res))
                {
                    report.fail("transaction validity",
                        "unexpected invalid transaction: " + get<std::error_code>(res).message());
                    return;
                }
            }

            report.check_eq("logs hash", logs_hash, expected.logs_hash);
            report.check_eq("state root", state_root, expected.state_hash);
        }
    }
}
}  // namespace evmone::test
