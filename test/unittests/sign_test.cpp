// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>
#include <test/utils/rlp.hpp>
#include <test/utils/rlp_encode.hpp>
#include <test/utils/sign.hpp>

using namespace evmone::literals;
using namespace evmone;
using namespace evmone::test;
using Type = state::Transaction::Type;

namespace
{
/// The full-size key of the sender used by the ethereum/tests.
constexpr auto SECRET_KEY =
    0x45a915e4d060149eb4365960e6a7a45f334393093061116b197e3240065ff2d8_bytes32;
constexpr auto SIGNER = 0xa94f5374fce5edbc8e2a8697c15331677e6ebf0b_address;

/// Recovers the sender from the serialized @p tx.
std::optional<Address> recover(const state::Transaction& tx)
{
    const auto txbytes = rlp::encode(tx);
    const auto decoded = state::decode_transaction(txbytes);
    return decoded.has_value() ? state::recover_sender(*decoded, txbytes) : std::nullopt;
}
}  // namespace

TEST(sign, transaction_types)
{
    for (const auto type :
        {Type::legacy, Type::access_list, Type::eip1559, Type::blob, Type::set_code})
    {
        state::Transaction tx{.type = type, .to = 0xc0de_address, .chain_id = 1};

        // Nonces give different hashes, covering both values of y_parity.
        uint64_t parities = 0;
        for (tx.nonce = 0; tx.nonce < 8; ++tx.nonce)
        {
            sign_transaction(tx, SECRET_KEY);
            EXPECT_EQ(recover(tx), SIGNER);
            parities |= uint64_t{1} << (type == Type::legacy ? tx.v - 27 : tx.v);
        }
        EXPECT_EQ(parities, 0b11u);
    }
}

TEST(sign, transaction_legacy_protected)
{
    // Signing again keeps the form (EIP-155), from the chain id 0 to the largest one fitting v.
    for (const uint64_t chain_id : {uint64_t{0}, uint64_t{1}, uint64_t{0x7fffffffffffffed}})
    {
        state::Transaction tx{.chain_id = chain_id, .v = 35};
        for (tx.nonce = 0; tx.nonce < 8; ++tx.nonce)
        {
            sign_transaction(tx, SENDER_SECRET_KEY);
            EXPECT_EQ((tx.v - 35) / 2, chain_id);
            EXPECT_EQ(recover(tx), SENDER);
        }
    }
}

TEST(sign, authorization)
{
    state::Authorization auth{.chain_id = 1, .addr = 0xde1e_address};
    for (auth.nonce = 0; auth.nonce < 8; ++auth.nonce)
    {
        sign_authorization(auth, SECRET_KEY);
        EXPECT_EQ(state::recover_authority(auth), SIGNER);
    }
}
