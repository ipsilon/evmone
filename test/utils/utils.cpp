// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2023 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "utils.hpp"

namespace evmone
{
std::string_view to_string(Revision rev) noexcept
{
    switch (rev)
    {
    case Revision::FRONTIER:
        return "Frontier";
    case Revision::HOMESTEAD:
        return "Homestead";
    case Revision::TANGERINE_WHISTLE:
        return "TangerineWhistle";
    case Revision::SPURIOUS_DRAGON:
        return "SpuriousDragon";
    case Revision::BYZANTIUM:
        return "Byzantium";
    case Revision::PETERSBURG:
        return "Petersburg";
    case Revision::ISTANBUL:
        return "Istanbul";
    case Revision::BERLIN:
        return "Berlin";
    case Revision::LONDON:
        return "London";
    case Revision::PARIS:
        return "Paris";
    case Revision::SHANGHAI:
        return "Shanghai";
    case Revision::CANCUN:
        return "Cancun";
    case Revision::PRAGUE:
        return "Prague";
    case Revision::OSAKA:
        return "Osaka";
    case Revision::AMSTERDAM:
        return "Amsterdam";
    case Revision::EXPERIMENTAL:
        return "Experimental";
    }
    return "<unknown>";
}

std::ostream& operator<<(std::ostream& os, Revision rev)
{
    return os << to_string(rev);
}

std::ostream& operator<<(std::ostream& os, const Address& addr)
{
    return os << test::hex0x(addr);
}

std::ostream& operator<<(std::ostream& os, const Bytes32& b)
{
    return os << test::hex0x(b);
}
}  // namespace evmone

namespace evmone::test
{

Revision to_rev(std::string_view s)
{
    if (s == "Frontier")
        return Revision::FRONTIER;
    if (s == "Homestead")
        return Revision::HOMESTEAD;
    if (s == "TangerineWhistle" || s == "EIP150")
        return Revision::TANGERINE_WHISTLE;
    if (s == "SpuriousDragon" || s == "EIP158")
        return Revision::SPURIOUS_DRAGON;
    if (s == "Byzantium")
        return Revision::BYZANTIUM;
    if (s == "Petersburg" || s == "ConstantinopleFix")
        return Revision::PETERSBURG;
    if (s == "Istanbul")
        return Revision::ISTANBUL;
    if (s == "Berlin")
        return Revision::BERLIN;
    if (s == "London" || s == "ArrowGlacier")
        return Revision::LONDON;
    if (s == "Paris" || s == "Merge")
        return Revision::PARIS;
    if (s == "Shanghai")
        return Revision::SHANGHAI;
    if (s == "Cancun")
        return Revision::CANCUN;
    if (s == "Prague")
        return Revision::PRAGUE;
    if (s == "Osaka")
        return Revision::OSAKA;
    if (s == "Amsterdam")
        return Revision::AMSTERDAM;
    if (s == "BPO1" || s == "BPO2")
        return Revision::OSAKA;
    if (s == "AmsterdamBPOIncrease" || s == "AmsterdamBPODecrease")
        return Revision::AMSTERDAM;
    if (s == "OsakaToBPO1AtTime15k")
        return Revision::OSAKA;
    if (s == "BPO1ToBPO2AtTime15k")
        return Revision::OSAKA;
    if (s == "BPO2ToAmsterdamAtTime15k")
        return Revision::OSAKA;
    if (s == "AmsterdamToBPOIncreaseAtTime15k" || s == "AmsterdamToBPODecreaseAtTime15k")
        return Revision::AMSTERDAM;
    if (s == "Experimental")
        return Revision::EXPERIMENTAL;
    throw std::invalid_argument{"unknown revision: " + std::string{s}};
}

RevisionSchedule to_rev_schedule(std::string_view s)
{
    if (s == "BerlinToLondonAt5")
        return {Revision::BERLIN, Revision::LONDON, 5};
    if (s == "ParisToShanghaiAtTime15k")
        return {Revision::PARIS, Revision::SHANGHAI, 15'000};
    if (s == "ShanghaiToCancunAtTime15k")
        return {Revision::SHANGHAI, Revision::CANCUN, 15'000};
    if (s == "CancunToPragueAtTime15k")
        return {Revision::CANCUN, Revision::PRAGUE, 15'000};
    if (s == "PragueToOsakaAtTime15k")
        return {Revision::PRAGUE, Revision::OSAKA, 15'000};
    if (s == "BPO2ToAmsterdamAtTime15k")
        return {Revision::OSAKA, Revision::AMSTERDAM, 15'000};

    const auto single_rev = to_rev(s);
    return {single_rev, single_rev, 0};
}

}  // namespace evmone::test
