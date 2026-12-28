// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2018 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <evmc/evmc.hpp>
#include <evmc/hex.hpp>
#include <evmone/evmone.hpp>
#include <intx/intx.hpp>
#include <algorithm>

namespace evmone
{
/// Returns the name of @p rev.
std::string_view to_string(Revision rev) noexcept;

/// Writes the name of @p rev to @p os.
std::ostream& operator<<(std::ostream& os, Revision rev);

/// Writes @p addr to @p os as hex with 0x prefix.
std::ostream& operator<<(std::ostream& os, const Address& addr);

/// Writes @p b to @p os as hex with 0x prefix.
std::ostream& operator<<(std::ostream& os, const Bytes32& b);
}  // namespace evmone

namespace evmone::test
{
using evmc::bytes;
using evmc::bytes_view;
using evmc::from_hex;
using evmc::from_spaced_hex;
using evmc::hex;
using evmone::Revision;

/// The EVM revision schedule based on timestamps.
struct RevisionSchedule
{
    /// The revision of the first block.
    Revision genesis_rev = Revision::FRONTIER;

    /// The final revision to transition to.
    Revision final_rev = genesis_rev;

    /// The timestamp of the transition to the final revision.
    int64_t transition_time = 0;

    /// Returns the specific revision for the given timestamp.
    [[nodiscard]] Revision get_revision(int64_t timestamp) const noexcept
    {
        return timestamp >= transition_time ? final_rev : genesis_rev;
    }
};

/// Translates tests fork name to EVM revision
Revision to_rev(std::string_view s);

/// Translates tests fork name to the EVM revision schedule.
RevisionSchedule to_rev_schedule(std::string_view s);

/// Converts an integer to hex string representation with 0x prefix.
///
/// This handles also builtin types like uint64_t. Not optimal but works for now.
inline std::string hex0x(const intx::uint256& v)
{
    return "0x" + intx::hex(v);
}

/// Encodes bytes as hex with 0x prefix.
inline std::string hex0x(bytes_view v)
{
    return "0x" + evmc::hex(v);
}

/// Encodes the address as hex.
inline std::string hex(const Address& addr)
{
    return evmc::hex({addr.bytes, sizeof(addr)});
}

/// Encodes the address as hex with 0x prefix.
inline std::string hex0x(const Address& addr)
{
    return hex0x({addr.bytes, sizeof(addr)});
}

/// Encodes the 32-byte value as hex.
inline std::string hex(const Bytes32& b)
{
    return evmc::hex({b.bytes, sizeof(b)});
}

/// Encodes the 32-byte value as hex with 0x prefix.
inline std::string hex0x(const Bytes32& b)
{
    return hex0x({b.bytes, sizeof(b)});
}

/// Converts a string to bytes by casting individual characters.
inline bytes to_bytes(std::string_view s)
{
    return {s.begin(), s.end()};
}

/// Produces bytes out of string literal.
inline bytes operator""_b(const char* data, size_t size)
{
    return to_bytes({data, size});
}

inline bytes operator""_hex(const char* s, size_t size)
{
    return from_spaced_hex({s, size}).value();
}

}  // namespace evmone::test
