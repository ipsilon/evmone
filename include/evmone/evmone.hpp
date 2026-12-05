// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2026 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <evmone/common.hpp>
#include <cstdint>
#include <memory>
#include <string_view>

namespace evmone
{
/// Returns the version of the evmone library.
EVMONE_EXPORT std::string_view version() noexcept;

/// The Ethereum and EVM revisions (forks), in activation order.
///
/// Each revision names its hard fork meta EIP and lists the EIPs it enables in the execution layer.
enum class Revision : uint32_t
{
    /// Frontier: the revision Ethereum launched with.
    FRONTIER = 0,

    /// Homestead (https://eips.ethereum.org/EIPS/eip-606):
    /// - EIP-2: Homestead Hard-fork Changes
    /// - EIP-7: DELEGATECALL
    HOMESTEAD = 1,

    /// Tangerine Whistle (https://eips.ethereum.org/EIPS/eip-608):
    /// - EIP-150: Gas cost changes for IO-heavy operations
    TANGERINE_WHISTLE = 2,

    /// Spurious Dragon (https://eips.ethereum.org/EIPS/eip-607):
    /// - EIP-155: Simple replay attack protection
    /// - EIP-160: EXP cost increase
    /// - EIP-161: State trie clearing (invariant-preserving alternative)
    /// - EIP-170: Contract code size limit
    SPURIOUS_DRAGON = 3,

    /// Byzantium (https://eips.ethereum.org/EIPS/eip-609):
    /// - EIP-100: Change difficulty adjustment to target mean block time including uncles
    /// - EIP-140: REVERT instruction
    /// - EIP-196: Precompiled contracts for addition and scalar multiplication on the elliptic
    ///            curve alt_bn128
    /// - EIP-197: Precompiled contracts for optimal ate pairing check on the elliptic curve
    ///            alt_bn128
    /// - EIP-198: Big integer modular exponentiation
    /// - EIP-211: New opcodes: RETURNDATASIZE and RETURNDATACOPY
    /// - EIP-214: New opcode STATICCALL
    /// - EIP-658: Embedding transaction status code in receipts
    BYZANTIUM = 4,

    /// Petersburg (https://eips.ethereum.org/EIPS/eip-1716): Constantinople
    /// (https://eips.ethereum.org/EIPS/eip-1013) without EIP-1283, as activated on mainnet:
    /// - EIP-145: Bitwise shifting instructions in EVM
    /// - EIP-1014: Skinny CREATE2
    /// - EIP-1052: EXTCODEHASH opcode
    PETERSBURG = 5,

    /// Istanbul (https://eips.ethereum.org/EIPS/eip-1679):
    /// - EIP-152: Add BLAKE2 compression function `F` precompile
    /// - EIP-1108: Reduce alt_bn128 precompile gas costs
    /// - EIP-1344: ChainID opcode
    /// - EIP-1884: Repricing for trie-size-dependent opcodes
    /// - EIP-2028: Transaction data gas cost reduction
    /// - EIP-2200: Structured Definitions for Net Gas Metering
    ISTANBUL = 6,

    /// Berlin (https://eips.ethereum.org/EIPS/eip-7568):
    /// - EIP-2565: ModExp Gas Cost
    /// - EIP-2718: Typed Transaction Envelope
    /// - EIP-2929: Gas cost increases for state access opcodes
    /// - EIP-2930: Optional access lists
    BERLIN = 7,

    /// London (https://eips.ethereum.org/EIPS/eip-7568):
    /// - EIP-1559: Fee market change for ETH 1.0 chain
    /// - EIP-3198: BASEFEE opcode
    /// - EIP-3529: Reduction in refunds
    /// - EIP-3541: Reject new contract code starting with the 0xEF byte
    LONDON = 8,

    /// Paris, The Merge (https://eips.ethereum.org/EIPS/eip-7568):
    /// - EIP-3675: Upgrade consensus to Proof-of-Stake
    /// - EIP-4399: Supplant DIFFICULTY opcode with PREVRANDAO
    PARIS = 9,

    /// Shanghai (https://eips.ethereum.org/EIPS/eip-7568):
    /// - EIP-3651: Warm COINBASE
    /// - EIP-3855: PUSH0 instruction
    /// - EIP-3860: Limit and meter initcode
    /// - EIP-4895: Beacon chain push withdrawals as operations
    SHANGHAI = 10,

    /// Cancun, Dencun (https://eips.ethereum.org/EIPS/eip-7569):
    /// - EIP-1153: Transient storage opcodes
    /// - EIP-4788: Beacon block root in the EVM
    /// - EIP-4844: Shard Blob Transactions
    /// - EIP-5656: MCOPY - Memory copying instruction
    /// - EIP-6780: SELFDESTRUCT only in same transaction
    /// - EIP-7516: BLOBBASEFEE instruction
    CANCUN = 11,

    /// Prague, Pectra (https://eips.ethereum.org/EIPS/eip-7600):
    /// - EIP-2537: Precompile for BLS12-381 curve operations
    /// - EIP-2935: Serve historical block hashes from state
    /// - EIP-6110: Supply validator deposits on chain
    /// - EIP-7002: Execution layer triggerable withdrawals
    /// - EIP-7251: Increase the MAX_EFFECTIVE_BALANCE
    /// - EIP-7623: Increase calldata cost
    /// - EIP-7685: General purpose execution layer requests
    /// - EIP-7691: Blob throughput increase
    /// - EIP-7702: Set Code for EOAs
    /// - EIP-7840: Add blob schedule to EL config files
    PRAGUE = 12,

    /// Osaka, Fusaka (https://eips.ethereum.org/EIPS/eip-7607):
    /// - EIP-7594: PeerDAS - Peer Data Availability Sampling
    /// - EIP-7823: Set upper bounds for MODEXP
    /// - EIP-7825: Transaction Gas Limit Cap
    /// - EIP-7883: ModExp Gas Cost Increase
    /// - EIP-7892: Blob Parameter Only Hardforks
    /// - EIP-7918: Blob base fee bounded by execution cost
    /// - EIP-7934: RLP Execution Block Size Limit
    /// - EIP-7939: Count leading zeros (CLZ) opcode
    /// - EIP-7951: Precompile for secp256r1 Curve Support
    OSAKA = 13,

    /// Amsterdam, Glamsterdam (https://eips.ethereum.org/EIPS/eip-7773):
    /// - EIP-2780: Resource-Based Intrinsic Transaction Gas
    /// - EIP-7708: ETH Transfers Emit a Log
    /// - EIP-7732: Enshrined Proposer-Builder Separation
    /// - EIP-7778: Block Gas Accounting without Refunds
    /// - EIP-7843: SLOTNUM Opcode
    /// - EIP-7928: Block-Level Access Lists
    /// - EIP-7954: Increase Maximum Contract Size
    /// - EIP-7976: Increase Calldata Floor Cost
    /// - EIP-7981: Increase Access List Cost
    /// - EIP-7997: Deterministic Factory Contract
    /// - EIP-8024: Backward Compatible SWAPN, DUPN, EXCHANGE
    /// - EIP-8037: State Creation Gas Cost Increase
    /// - EIP-8038: State-Access Gas Cost Update
    /// - EIP-8246: Remove SELFDESTRUCT Burn
    /// - EIP-8282: Builder Execution Requests
    AMSTERDAM = 14,

    /// The features not scheduled for a fork yet.
    EXPERIMENTAL = 15,

    /// The last revision.
    MAX = EXPERIMENTAL,

    /// The latest revision with finalized specification.
    LATEST_STABLE = AMSTERDAM,
};

class VM;

struct VMDeleter
{
    // TODO(GCC-13): Make it static.
    EVMONE_EXPORT void operator()(VM* vm) const noexcept;
};

/// The owning pointer to a VM.
using VMPtr = std::unique_ptr<VM, VMDeleter>;

/// Creates an evmone VM. The result is never null.
EVMONE_EXPORT VMPtr create_vm() noexcept;

class VMContext;

struct VMContextDeleter
{
    // TODO(GCC-13): Make it static.
    EVMONE_EXPORT void operator()(VMContext* vm_ctx) const noexcept;
};

/// The owning pointer to a VM context.
using VMContextPtr = std::unique_ptr<VMContext, VMContextDeleter>;

/// Creates a VM context for the evmone VMs. The result is never null.
///
/// Any evmone VM can execute with the context. Executions with different contexts may run at
/// the same time if at most one of them has tracing enabled. A context should be reused.
///
/// The context allocates memory for the EVM stacks and memories of its executions: 16 MiB when
/// created and more when they don't fit. The memory it holds only grows until it is destroyed.
/// An execution whose EVM memory exceeds 64 MiB aborts the process. The memory expansion to it
/// costs over 8e9 gas, more than a transaction can have since Osaka (EIP-7825). For other
/// executions, such as transactions before Osaka, the host must keep the gas below 8e9.
///
/// If a call returns more gas than it was given, which the API forbids, the process can abort
/// when the EVM memory of the caller grows. An execution nested in another at the same or a lower
/// depth, also forbidden, aborts the process when it starts.
EVMONE_EXPORT VMContextPtr create_vm_context() noexcept;
}  // namespace evmone
