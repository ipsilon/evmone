// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <test/state/transaction.hpp>

namespace evmone::test
{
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
