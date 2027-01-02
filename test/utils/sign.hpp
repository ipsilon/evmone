// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <test/state/transaction.hpp>

namespace evmone::test
{
/// The default sender of the test transactions, also in the exported state tests.
constexpr auto SENDER = 0xe100713FC15400D1e94096a545879E7c6407001e_address;

/// The secret key of the SENDER.
constexpr auto SENDER_SECRET_KEY =
    0x00000000000000000000000000000000000000000000000000000002b1263d2b_bytes32;

/// Signs the transaction: sets its v, r and s.
///
/// A legacy transaction is signed in the protected form if its v already has it,
/// see Transaction::chain_id_protected(). Its chain id must be small enough for v to fit 64 bits.
///
/// The signature is valid but not secure: it reveals the secret key.
void sign_transaction(state::Transaction& tx, const Bytes32& secret_key) noexcept;

/// Signs the authorization: sets its y_parity, r and s (EIP-7702).
///
/// The signature is valid but not secure: it reveals the secret key.
void sign_authorization(state::Authorization& auth, const Bytes32& secret_key) noexcept;
}  // namespace evmone::test
