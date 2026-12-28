// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2019 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "constants.hpp"
#include "instructions.hpp"

namespace evmone::instr::core
{
namespace
{
/// The gas cost specification for storage instructions.
struct StorageCostSpec
{
    bool net_cost;        ///< Is this net gas cost metering schedule?
    int16_t warm_access;  ///< Storage warm access cost, YP: G_{warmaccess}
    int16_t set;          ///< Storage addition cost, YP: G_{sset}
    int16_t reset;        ///< Storage modification cost, YP: G_{sreset}
    int16_t clear;        ///< Storage deletion refund, YP: R_{sclear}
    int16_t cold;         ///< Additional cold access cost (EIP-2929).
};

/// Table of gas cost specification for storage instructions per EVM revision.
/// TODO: This can be moved to instruction traits and be used in other places: e.g.
///       SLOAD cost, replacement for WARM_ACCESS.
constexpr auto STORAGE_COST_SPEC = [] noexcept {
    RevisionArray<StorageCostSpec> tbl{};

    // Legacy cost schedule.
    for (const auto rev : {Revision::FRONTIER, Revision::HOMESTEAD, Revision::TANGERINE_WHISTLE,
             Revision::SPURIOUS_DRAGON, Revision::BYZANTIUM, Revision::PETERSBURG})
        tbl[rev] = {false, 200, 20000, 5000, 15000, 0};

    // Net cost schedule.
    tbl[Revision::ISTANBUL] = {true, 800, 20000, 5000, 15000, 0};
    tbl[Revision::BERLIN] = {
        true, WARM_ACCESS, 20000, 5000 - COLD_STORAGE_ACCESS, 15000, COLD_STORAGE_ACCESS};
    tbl[Revision::LONDON] = {
        true, WARM_ACCESS, 20000, 5000 - COLD_STORAGE_ACCESS, 4800, COLD_STORAGE_ACCESS};
    tbl[Revision::PARIS] = tbl[Revision::LONDON];
    tbl[Revision::SHANGHAI] = tbl[Revision::LONDON];
    tbl[Revision::CANCUN] = tbl[Revision::LONDON];
    tbl[Revision::PRAGUE] = tbl[Revision::LONDON];
    tbl[Revision::OSAKA] = tbl[Revision::LONDON];

    tbl[Revision::AMSTERDAM] = tbl[Revision::LONDON];
    tbl[Revision::AMSTERDAM].set = WARM_ACCESS + STORAGE_WRITE;
    tbl[Revision::AMSTERDAM].reset = tbl[Revision::AMSTERDAM].set;
    tbl[Revision::AMSTERDAM].clear = (STORAGE_WRITE + COLD_STORAGE_ACCESS) * 4800 / 5000;
    tbl[Revision::AMSTERDAM].cold = ADDITIONAL_COLD_STORAGE_ACCESS;

    tbl[Revision::EXPERIMENTAL] = tbl[Revision::AMSTERDAM];
    return tbl;
}();


struct StorageStoreCost
{
    int16_t gas_cost;
    int16_t gas_refund;
};

// The lookup table of SSTORE costs by the storage update status.
constexpr auto SSTORE_COSTS = [] noexcept {
    RevisionArray<std::array<StorageStoreCost, EVMC_STORAGE_MODIFIED_RESTORED + 1>> tbl{};

    for (auto r = std::to_underlying(Revision::FRONTIER); r <= std::to_underlying(Revision::MAX);
        ++r)
    {
        const auto rev = static_cast<Revision>(r);
        auto& e = tbl[rev];
        if (const auto c = STORAGE_COST_SPEC[rev]; !c.net_cost)  // legacy
        {
            e[EVMC_STORAGE_ADDED] = {c.set, 0};
            e[EVMC_STORAGE_DELETED] = {c.reset, c.clear};
            e[EVMC_STORAGE_MODIFIED] = {c.reset, 0};
            e[EVMC_STORAGE_ASSIGNED] = e[EVMC_STORAGE_MODIFIED];
            e[EVMC_STORAGE_DELETED_ADDED] = e[EVMC_STORAGE_ADDED];
            e[EVMC_STORAGE_MODIFIED_DELETED] = e[EVMC_STORAGE_DELETED];
            e[EVMC_STORAGE_DELETED_RESTORED] = e[EVMC_STORAGE_ADDED];
            e[EVMC_STORAGE_ADDED_DELETED] = e[EVMC_STORAGE_DELETED];
            e[EVMC_STORAGE_MODIFIED_RESTORED] = e[EVMC_STORAGE_MODIFIED];
        }
        else  // net cost
        {
            e[EVMC_STORAGE_ASSIGNED] = {c.warm_access, 0};
            e[EVMC_STORAGE_ADDED] = {c.set, 0};
            e[EVMC_STORAGE_DELETED] = {c.reset, c.clear};
            e[EVMC_STORAGE_MODIFIED] = {c.reset, 0};
            e[EVMC_STORAGE_DELETED_ADDED] = {c.warm_access, static_cast<int16_t>(-c.clear)};
            e[EVMC_STORAGE_MODIFIED_DELETED] = {c.warm_access, c.clear};
            e[EVMC_STORAGE_DELETED_RESTORED] = {
                c.warm_access, static_cast<int16_t>(c.reset - c.warm_access - c.clear)};
            e[EVMC_STORAGE_ADDED_DELETED] = {
                c.warm_access, static_cast<int16_t>(c.set - c.warm_access)};
            e[EVMC_STORAGE_MODIFIED_RESTORED] = {
                c.warm_access, static_cast<int16_t>(c.reset - c.warm_access)};
        }
    }

    return tbl;
}();
}  // namespace

Result sload(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    auto& x = stack.top();
    const auto key = intx::be::store<evmc::bytes32>(x);

    if (state.rev >= Revision::BERLIN &&
        state.host.access_storage(state.msg->recipient, key) == EVMC_ACCESS_COLD)
    {
        // The warm storage access cost is already applied (from the cost table).
        // Here we need to apply additional cold storage access cost.
        if ((gas_left -= ADDITIONAL_COLD_STORAGE_ACCESS) < 0)
            return {EVMC_OUT_OF_GAS, gas_left};
    }

    x = intx::be::load<uint256>(state.host.get_storage(state.msg->recipient, key));

    return {EVMC_SUCCESS, gas_left};
}

Result sstore(StackTop stack, int64_t gas_left, ExecutionState& state) noexcept
{
    if (state.in_static_mode())
        return {EVMC_STATIC_MODE_VIOLATION, gas_left};

    if (state.rev >= Revision::ISTANBUL && gas_left <= CALL_STIPEND)
        return {EVMC_OUT_OF_GAS, gas_left};

    const auto key = intx::be::store<evmc::bytes32>(stack.pop());
    const auto value = intx::be::store<evmc::bytes32>(stack.pop());

    const auto gas_cost_cold =
        (state.rev >= Revision::BERLIN &&
            state.host.access_storage(state.msg->recipient, key) == EVMC_ACCESS_COLD) ?
            STORAGE_COST_SPEC[state.rev].cold :
            0;
    const auto status = state.host.set_storage(state.msg->recipient, key, value);

    const auto [gas_cost_warm, gas_refund] = SSTORE_COSTS[state.rev][status];
    const auto gas_cost = gas_cost_warm + gas_cost_cold;
    if ((gas_left -= gas_cost) < 0)
        return {EVMC_OUT_OF_GAS, gas_left};

    if (state.rev >= Revision::AMSTERDAM)
    {
        // The refill part can be done here because gas_left check always succeeds in this case.
        static_assert(COLD_STORAGE_ACCESS + WARM_ACCESS <= CALL_STIPEND);
        if (status == EVMC_STORAGE_ADDED_DELETED)
            state.state_gas.refill(gas_left, STORAGE_SET_STATE_GAS);
        else if (status == EVMC_STORAGE_ADDED &&
                 !state.state_gas.charge(gas_left, STORAGE_SET_STATE_GAS))
            return {EVMC_OUT_OF_GAS, gas_left};
    }

    state.gas_refund += gas_refund;
    return {EVMC_SUCCESS, gas_left};
}
}  // namespace evmone::instr::core
