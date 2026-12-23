// evmone: Fast Ethereum Virtual Machine implementation
// Copyright 2022 The evmone Authors.
// SPDX-License-Identifier: Apache-2.0

#include "error_matching.hpp"
#include "statetest.hpp"
#include "utils.hpp"
#include <evmone/delegation.hpp>
#include <nlohmann/json.hpp>
#include <test/state/precompiles.hpp>

namespace evmone::test
{
namespace json = nlohmann;
using evmc::from_hex;

template <>
uint8_t from_json<uint8_t>(const json::json& j)
{
    const auto ret = std::stoul(j.get<std::string>(), nullptr, 16);
    if (ret > std::numeric_limits<uint8_t>::max())
        throw std::out_of_range("from_json<uint8_t>: value > 0xFF");

    return static_cast<uint8_t>(ret);
}

template <>
uint16_t from_json<uint16_t>(const json::json& j)
{
    const auto ret = std::stoul(j.get<std::string>(), nullptr, 16);
    if (ret > std::numeric_limits<uint16_t>::max())
        throw std::out_of_range("from_json<uint16_t>: value > 0xFFFF");

    return static_cast<uint16_t>(ret);
}

template <>
uint32_t from_json<uint32_t>(const json::json& j)
{
    const auto ret = std::stoul(j.get<std::string>(), nullptr, 16);
    if (ret > std::numeric_limits<uint32_t>::max())
        throw std::out_of_range("from_json<uint32_t>: value > 0xFFFFFFFF");

    return static_cast<uint32_t>(ret);
}

template <typename T>
static std::optional<T> integer_from_json(const json::json& j)
{
    if (j.is_number_integer())
        return j.get<T>();

    if (!j.is_string())
        return {};

    const auto s = j.get<std::string>();

    // Always load integers as unsigned and cast to the required type.
    // This will work for cases where a test case uses uint64 timestamps while we use int64.
    // TODO: Change timestamp type to uint64.
    size_t num_processed = 0;
    const auto v = static_cast<T>(std::stoull(s, &num_processed, 0));
    if (num_processed == 0 || num_processed != s.size())
        return {};
    return v;
}

template <>
int64_t from_json<int64_t>(const json::json& j)
{
    const auto v = integer_from_json<int64_t>(j);
    if (!v.has_value())
        throw std::invalid_argument("from_json<int64_t>: must be integer or string of integer");
    return *v;
}

template <>
uint64_t from_json<uint64_t>(const json::json& j)
{
    const auto v = integer_from_json<uint64_t>(j);
    if (!v.has_value())
        throw std::invalid_argument("from_json<uint64_t>: must be integer or string of integer");
    return *v;
}

template <>
bytes from_json<bytes>(const json::json& j)
{
    return from_hex(j.get<std::string>()).value();
}

template <>
Address from_json<Address>(const json::json& j)
{
    const auto v = evmc::from_hex<Address>(j.get<std::string>());
    if (!v.has_value())
        throw std::invalid_argument("from_json<Address>: must be hexadecimal string");
    return *v;
}

template <>
Bytes32 from_json<Bytes32>(const json::json& j)
{
    const auto s = j.get<std::string>();
    if (s == "0" || s == "0x0")  // Special case to handle "0". Required by exec-spec-tests.
        return {};               // TODO: Get rid of it.

    const auto opt_hash = evmc::from_hex<Bytes32>(s);
    if (!opt_hash)
        throw std::invalid_argument("invalid hash: " + s);
    return *opt_hash;
}

template <>
Hash from_json<Hash>(const json::json& j)
{
    return Hash{from_json<Bytes32>(j)};
}

template <>
state::BloomFilter from_json<state::BloomFilter>(const json::json& j)
{
    const auto data = from_hex(j.get<std::string>());
    state::BloomFilter bloom;
    if (!data.has_value() || data->size() != std::size(bloom.bytes))
        throw std::invalid_argument(
            "from_json<BloomFilter>: must be hexadecimal string of 256 bytes");
    std::ranges::copy(*data, bloom.bytes);
    return bloom;
}

template <>
intx::uint256 from_json<intx::uint256>(const json::json& j)
{
    const auto s = j.get<std::string>();
    if (s.starts_with("0x:bigint "))
        return std::numeric_limits<intx::uint256>::max();  // Fake it
    return intx::from_string<intx::uint256>(s);
}

template <>
state::AccessList from_json<state::AccessList>(const json::json& j)
{
    state::AccessList o;
    for (const auto& a : j)
    {
        std::vector<Bytes32> storage_access_list;
        for (const auto& storage_key : a.at("storageKeys"))
            storage_access_list.emplace_back(from_json<Bytes32>(storage_key));
        o.emplace_back(from_json<Address>(a.at("address")), std::move(storage_access_list));
    }
    return o;
}

template <>
state::AuthorizationList from_json<state::AuthorizationList>(const json::json& j)
{
    state::AuthorizationList o;
    for (const auto& a : j)
    {
        state::Authorization authorization{};
        authorization.chain_id = from_json<uint256>(a.at("chainId"));
        authorization.addr = from_json<Address>(a.at("address"));
        authorization.nonce = from_json<uint64_t>(a.at("nonce"));
        authorization.r = from_json<uint256>(a.at("r"));
        authorization.s = from_json<uint256>(a.at("s"));
        authorization.y_parity = from_json<uint8_t>(a.at("v"));
        o.emplace_back(authorization);
    }
    return o;
}

template <>
state::BlobParams from_json<state::BlobParams>(const json::json& j)
{
    assert(j.is_object());
    state::BlobParams blob_params;
    blob_params.target = from_json<uint16_t>(j.at("target"));
    blob_params.max = from_json<uint16_t>(j.at("max"));
    blob_params.base_fee_update_fraction = from_json<uint32_t>(j.at("baseFeeUpdateFraction"));
    return blob_params;
}

template <>
BlobSchedule from_json<BlobSchedule>(const json::json& j)
{
    BlobSchedule blob_schedule;
    assert(j.is_object());
    for (const auto& [name, jschedule] : j.items())
    {
        blob_schedule[name] = from_json<state::BlobParams>(jschedule);
    }
    return blob_schedule;
}

// Based on calculateEIP1559BaseFee from ethereum/retesteth
static uint64_t calculate_current_base_fee_eip1559(
    uint64_t parent_gas_used, uint64_t parent_gas_limit, uint64_t parent_base_fee)
{
    // TODO: Make sure that 64-bit precision is good enough.
    static constexpr auto BASE_FEE_MAX_CHANGE_DENOMINATOR = 8;
    static constexpr auto ELASTICITY_MULTIPLIER = 2;

    uint64_t base_fee = 0;

    const auto parent_gas_target = parent_gas_limit / ELASTICITY_MULTIPLIER;

    if (parent_gas_used == parent_gas_target)
        base_fee = parent_base_fee;
    else if (parent_gas_used > parent_gas_target)
    {
        const auto gas_used_delta = parent_gas_used - parent_gas_target;
        const auto formula =
            parent_base_fee * gas_used_delta / parent_gas_target / BASE_FEE_MAX_CHANGE_DENOMINATOR;
        const auto base_fee_per_gas_delta = formula > 1 ? formula : 1;
        base_fee = parent_base_fee + base_fee_per_gas_delta;
    }
    else
    {
        const auto gas_used_delta = parent_gas_target - parent_gas_used;

        const auto base_fee_per_gas_delta_u128 =
            intx::uint128(parent_base_fee, 0) * intx::uint128(gas_used_delta, 0) /
            parent_gas_target / BASE_FEE_MAX_CHANGE_DENOMINATOR;

        const auto base_fee_per_gas_delta = base_fee_per_gas_delta_u128[0];
        if (parent_base_fee > base_fee_per_gas_delta)
            base_fee = parent_base_fee - base_fee_per_gas_delta;
        else
            base_fee = 0;
    }
    return base_fee;
}

template <>
state::Withdrawal from_json<state::Withdrawal>(const json::json& j)
{
    return {from_json<uint64_t>(j.at("index")), from_json<uint64_t>(j.at("validatorIndex")),
        from_json<Address>(j.at("address")), from_json<uint64_t>(j.at("amount"))};
}

state::BlockInfo from_json_with_rev(
    const json::json& j, Revision rev, state::BlobParams blob_params)
{
    // When prev_randao is not defined init it with the difficulty value.
    Bytes32 prev_randao;
    for (const auto key : {"currentRandom", "currentDifficulty", "parentDifficulty"})
    {
        if (const auto v = load_optional<Bytes32>(j, key))
        {
            prev_randao = *v;
            break;
        }
    }

    uint64_t base_fee = 0;
    if (const auto current_base_fee = load_optional<uint64_t>(j, "currentBaseFee"))
        base_fee = *current_base_fee;
    else if (const auto parent_base_fee = load_optional<uint64_t>(j, "parentBaseFee"))
    {
        base_fee = calculate_current_base_fee_eip1559(from_json<uint64_t>(j.at("parentGasUsed")),
            from_json<uint64_t>(j.at("parentGasLimit")), *parent_base_fee);
    }

    std::vector<state::Withdrawal> withdrawals;
    if (const auto withdrawals_it = j.find("withdrawals"); withdrawals_it != j.end())
    {
        for (const auto& withdrawal : *withdrawals_it)
            withdrawals.push_back(from_json<state::Withdrawal>(withdrawal));
    }

    std::vector<state::Ommer> ommers;
    if (const auto ommers_it = j.find("ommers"); ommers_it != j.end())
    {
        for (const auto& ommer : *ommers_it)
        {
            ommers.push_back(
                {from_json<Address>(ommer.at("address")), ommer.at("delta").get<uint32_t>()});
        }
    }

    uint64_t excess_blob_gas = 0;
    if (const auto parent_excess_blob_gas = load_optional<uint64_t>(j, "parentExcessBlobGas"))
    {
        const auto parent_blob_gas_used = from_json<uint64_t>(j.at("parentBlobGasUsed"));
        const auto parent_base_fee = from_json<uint64_t>(j.at("parentBaseFee"));
        const auto parent_blob_base_fee =
            state::compute_blob_gas_price(blob_params, *parent_excess_blob_gas);
        excess_blob_gas = state::calc_excess_blob_gas(rev, blob_params, parent_blob_gas_used,
            *parent_excess_blob_gas, parent_base_fee, parent_blob_base_fee);
    }
    else
        excess_blob_gas = load_or<uint64_t>(j, "currentExcessBlobGas", 0);

    return state::BlockInfo{
        .number = from_json<int64_t>(j.at("currentNumber")),
        .timestamp = from_json<int64_t>(j.at("currentTimestamp")),
        .parent_timestamp = load_or<int64_t>(j, "parentTimestamp", 0),
        .gas_limit = from_json<int64_t>(j.at("currentGasLimit")),
        .coinbase = from_json<Address>(j.at("currentCoinbase")),
        .difficulty = load_or<int64_t>(j, "currentDifficulty", 0),
        .parent_difficulty = load_or<int64_t>(j, "parentDifficulty", 0),
        .parent_ommers_hash = load_or<Hash>(j, "parentUncleHash", {}),
        .prev_randao = prev_randao,
        .parent_beacon_block_root = load_or<Hash>(j, "parentBeaconBlockRoot", {}),
        .base_fee = base_fee,
        .blob_gas_used = load_optional<uint64_t>(j, "blobGasUsed"),
        .excess_blob_gas = excess_blob_gas,
        .blob_base_fee = state::compute_blob_gas_price(blob_params, excess_blob_gas),
        .slot_number = load_optional<uint64_t>(j, "slotNumber"),
        .ommers = std::move(ommers),
        .withdrawals = std::move(withdrawals),
    };
}

template <>
TestBlockHashes from_json<TestBlockHashes>(const json::json& j)
{
    TestBlockHashes block_hashes;
    if (const auto block_hashes_it = j.find("blockHashes"); block_hashes_it != j.end())
    {
        for (const auto& [j_num, j_hash] : block_hashes_it->items())
            block_hashes[from_json<int64_t>(j_num)] = from_json<Hash>(j_hash);
    }
    return block_hashes;
}

template <>
TestState from_json<TestState>(const json::json& j)
{
    TestState o;
    assert(j.is_object());
    for (const auto& [j_addr, j_acc] : j.items())
    {
        auto& acc =
            o[from_json<Address>(j_addr)] = {.nonce = from_json<uint64_t>(j_acc.at("nonce")),
                .balance = from_json<intx::uint256>(j_acc.at("balance")),
                .code = from_json<bytes>(j_acc.at("code"))};
        acc.code_hash = keccak256(acc.code);

        if (const auto storage_it = j_acc.find("storage"); storage_it != j_acc.end())
        {
            for (const auto& [j_key, j_value] : storage_it->items())
            {
                if (const auto value = from_json<Bytes32>(j_value); value != Bytes32{})
                    acc.storage[from_json<Bytes32>(j_key)] = value;
            }
        }
    }
    return o;
}

/// Loads the `yParity` of a typed transaction, the name go-ethereum's JSON gives its signature's
/// `v`. Returns nothing for a legacy transaction, whose `v` also carries the chain id, or when the
/// key is absent; a `v` given alongside must agree with it.
static std::optional<uint64_t> load_y_parity(const json::json& j, state::Transaction::Type type)
{
    if (type == state::Transaction::Type::legacy)
        return std::nullopt;
    const auto y_parity = load_optional<uint64_t>(j, "yParity");
    if (!y_parity.has_value())
        return std::nullopt;
    if (*y_parity > 1)
        throw std::invalid_argument("invalid transaction: yParity must be 0 or 1");
    if (const auto v = load_optional<uint64_t>(j, "v"); v.has_value() && *v != *y_parity)
        throw std::invalid_argument("invalid transaction: v and yParity do not match");
    return y_parity;
}

/// Load common parts of Transaction or TestMultiTransaction.
static void from_json_tx_common(const json::json& j, state::Transaction& o)
{
    // `sender` is not provided for transactions in invalid blocks.
    o.sender = load_or<Address>(j, "sender", {});
    o.nonce = from_json<uint64_t>(j.at("nonce"));
    // The EIP-155 tests give chain ids over 64 bits: load them as 0, which no test chain has.
    const auto chain_id = load_or<intx::uint256>(j, "chainId", 1);
    o.chain_id =
        chain_id <= std::numeric_limits<uint64_t>::max() ? static_cast<uint64_t>(chain_id) : 0;

    if (const auto to_it = j.find("to"); to_it != j.end())
    {
        if (!to_it->is_null() && !to_it->get<std::string>().empty())
            o.to = from_json<Address>(*to_it);
    }

    if (const auto gas_price_it = j.find("gasPrice"); gas_price_it != j.end())
    {
        o.type = state::Transaction::Type::legacy;
        o.max_gas_price = from_json<intx::uint256>(*gas_price_it);
        o.max_priority_gas_price = o.max_gas_price;
        if (j.contains("maxFeePerGas") || j.contains("maxPriorityFeePerGas"))
        {
            throw std::invalid_argument(
                "invalid transaction: contains both legacy and EIP-1559 fees");
        }
    }
    else
    {
        o.type = state::Transaction::Type::eip1559;
        o.max_gas_price = from_json<intx::uint256>(j.at("maxFeePerGas"));
        o.max_priority_gas_price = from_json<intx::uint256>(j.at("maxPriorityFeePerGas"));
    }

    if (const auto it = j.find("maxFeePerBlobGas"); it != j.end())
        o.max_blob_gas_price = from_json<intx::uint256>(*it);

    if (const auto it = j.find("blobVersionedHashes"); it != j.end())
    {
        o.type = state::Transaction::Type::blob;
        for (const auto& hash : *it)
            o.blob_hashes.push_back(from_json<Hash>(hash));
    }
    else if (const auto au_it = j.find("authorizationList"); au_it != j.end())
    {
        o.type = state::Transaction::Type::set_code;
        o.authorization_list = from_json<state::AuthorizationList>(*au_it);
    }
}

template <>
state::Transaction from_json<state::Transaction>(const json::json& j)
{
    state::Transaction o;
    from_json_tx_common(j, o);

    if (const auto it = j.find("data"); it != j.end())
        o.data = from_json<bytes>(*it);
    else
        o.data = from_json<bytes>(j.at("input"));

    if (const auto it = j.find("gasLimit"); it != j.end())
        o.gas_limit = from_json<int64_t>(*it);
    else
        o.gas_limit = from_json<int64_t>(j.at("gas"));

    o.value = from_json<intx::uint256>(j.at("value"));

    if (const auto ac_it = j.find("accessList"); ac_it != j.end())
    {
        o.access_list = from_json<state::AccessList>(*ac_it);
        if (o.type == state::Transaction::Type::legacy)  // Upgrade tx type if tx has access list
            o.type = state::Transaction::Type::access_list;
    }

    if (const auto type_it = j.find("type"); type_it != j.end())
    {
        const auto inferred_type = std::to_underlying(o.type);
        const auto type = from_json<uint8_t>(*type_it);
        if (type != inferred_type)
            throw std::invalid_argument("wrong transaction type: " + std::to_string(type) +
                                        ", expected: " + std::to_string(inferred_type));
    }

    o.r = from_json<intx::uint256>(j.at("r"));
    o.s = from_json<intx::uint256>(j.at("s"));
    if (const auto y_parity = load_y_parity(j, o.type))
    {
        o.v = *y_parity;
    }
    else
    {
        // A legacy v over 64 bits encodes a chain id over 2**63 - 18 (EIP-155). Load it as the
        // largest v of the same y parity and chain id 0, which no test chain has.
        const auto v = from_json<intx::uint256>(j.at("v"));
        if (v <= std::numeric_limits<uint64_t>::max())
        {
            o.v = static_cast<uint64_t>(v);
        }
        else
        {
            o.v = static_cast<uint64_t>(v) | ~uint64_t{1};
            o.chain_id = 0;
        }
    }

    return o;
}

static void from_json(const json::json& j, TestMultiTransaction& o)
{
    from_json_tx_common(j, o);

    for (const auto& j_data : j.at("data"))
        o.inputs.emplace_back(from_json<bytes>(j_data));

    if (const auto ac_it = j.find("accessLists"); ac_it != j.end())
    {
        for (const auto& j_access_list : *ac_it)
            o.access_lists.emplace_back(from_json<state::AccessList>(j_access_list));
        if (o.type == state::Transaction::Type::legacy)  // Upgrade tx type if tx has access lists
            o.type = state::Transaction::Type::access_list;
    }

    for (const auto& j_gas_limit : j.at("gasLimit"))
        o.gas_limits.emplace_back(from_json<int64_t>(j_gas_limit));

    for (const auto& j_value : j.at("value"))
        o.values.emplace_back(from_json<intx::uint256>(j_value));

    if (const auto y_parity = load_y_parity(j, o.type))
        o.v = *y_parity;
    else
        o.v = load_or<uint64_t>(j, "v", 0);
}

static void from_json(const json::json& j, TestMultiTransaction::Indexes& o)
{
    o.input = j.at("data").get<size_t>();
    o.gas_limit = j.at("gas").get<size_t>();
    o.value = j.at("value").get<size_t>();
}

static void from_json(const json::json& j, StateTransitionTest::Case::Expectation& o)
{
    o.indexes = j.at("indexes").get<TestMultiTransaction::Indexes>();
    o.state_hash = from_json<Hash>(j.at("hash"));
    o.logs_hash = from_json<Hash>(j.at("logs"));
    if (const auto it = j.find("expectException"); it != j.end())
        o.exception = map_legacy_exception(it->get<std::string>());
    o.txbytes = load_optional<bytes>(j, "txbytes");
}

static void from_json(const json::json& j_t, StateTransitionTest& o)
{
    o.pre_state = from_json<TestState>(j_t.at("pre"));

    o.multi_tx = j_t.at("transaction").get<TestMultiTransaction>();

    o.block_hashes = from_json<TestBlockHashes>(j_t.at("env"));

    if (const auto info_it = j_t.find("_info"); info_it != j_t.end())
    {
        // Parse input labels to improve test readability.
        // EEST doesn't use labels, so exclude this code from coverage
        // to help with ethereum/tests -> EEST conversion.
        // LCOV_EXCL_START
        if (const auto labels_it = info_it->find("labels"); labels_it != info_it->end())
        {
            for (const auto& [j_id, j_label] : labels_it->items())
                o.input_labels.emplace(from_json<uint64_t>(j_id), j_label);
        }
        // LCOV_EXCL_STOP
    }

    uint64_t chain_id = 1;
    if (const auto config_it = j_t.find("config"); config_it != j_t.end())
    {
        o.blob_schedule = load_or<BlobSchedule>(*config_it, "blobSchedule", {});
        chain_id = load_or<uint64_t>(*config_it, "chainid", chain_id);
    }

    for (const auto& [rev_name, expectations] : j_t.at("post").items())
    {
        const auto rev = to_rev(rev_name);
        const auto blob_params = get_blob_params(rev, o.blob_schedule);
        auto block = from_json_with_rev(j_t.at("env"), rev, blob_params);
        block.chain_id = chain_id;
        o.cases.emplace_back(rev,
            expectations.get<std::vector<StateTransitionTest::Case::Expectation>>(),
            std::move(block));
    }
}

static void from_json(const json::json& j, std::vector<StateTransitionTest>& o)
{
    for (const auto& elem_it : j.items())
        o.emplace_back(make_state_test(elem_it.key(), elem_it.value()));
}

StateTransitionTest make_state_test(const std::string& name, const json::json& j)
{
    auto test = j.get<StateTransitionTest>();
    test.name = name;
    return test;
}

std::vector<StateTransitionTest> load_state_tests(std::istream& input)
{
    return json::json::parse(input).get<std::vector<StateTransitionTest>>();
}

void validate_state(const TestState& state, Revision rev)
{
    for (const auto& [addr, acc] : state)
    {
        if (state::is_precompile(rev, addr) && !acc.code.empty())
            throw std::invalid_argument("unexpected code at precompile address " + hex0x(addr));

        // From Prague, allow code starting with the EIP-7702 delegation magic also when it is not
        // a valid delegation designation (of other size). Such code cannot be created, but tests
        // use it to check that it is executed as code and not as a delegation.
        const bool allowedEF =
            (rev >= Revision::PRAGUE && acc.code.starts_with(DELEGATION_MAGIC)) ||
            // exceptions to EIP-3541 rule existing on Mainnet
            acc.code == "EF"_hex || acc.code == "EFF09f918bf09f9fa9"_hex;
        if (rev >= Revision::LONDON && !allowedEF && !acc.code.empty() && acc.code[0] == 0xEF)
            throw std::invalid_argument("unexpected code starting with 0xEF at " + hex0x(addr));

        if (rev >= Revision::PARIS && acc.code.empty() && acc.balance == 0 && acc.nonce == 0 &&
            !acc.storage.empty())
            throw std::invalid_argument("empty account with non-empty storage at " + hex0x(addr));

        for (const auto& [key, value] : acc.storage)
        {
            if (value == Bytes32{})
            {
                throw std::invalid_argument{"account " + hex0x(addr) +
                                            " contains invalid zero-value storage entry " +
                                            hex0x(key)};
            }
        }
    }
}
}  // namespace evmone::test
