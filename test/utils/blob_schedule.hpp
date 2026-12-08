// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2025 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <test/state/blob_params.hpp>

namespace evmone::test
{
using BlobSchedule = std::unordered_map<std::string, state::BlobParams>;

/// Returns the hardcoded blob params for the given EVM revision.
/// After Prague, the blob params should be taken from a BPO config. However, for unit tests this
/// function still can be used to get a reasonable default.
state::BlobParams get_blob_params(evmc_revision rev) noexcept;

/// Returns the blob params for the given fork name and EVM revision fallback.
state::BlobParams get_blob_params(
    evmc_revision rev, std::string_view fork, const BlobSchedule& blob_schedule);

/// Returns the blob params for given a description of a test network (e.g. transitioning
/// across two forks at some time), a blob schedule and the timestamp.
state::BlobParams get_blob_params(
    std::string_view network, const BlobSchedule& blob_schedule, int64_t timestamp);
}  // namespace evmone::test
