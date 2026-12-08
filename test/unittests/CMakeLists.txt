# evmone: Fast Ethereum Virtual Machine implementation
# Copyright 2018 The evmone Authors.
# SPDX-License-Identifier: Apache-2.0

# The internal evmone unit tests. The generic EVM ones are also built in.
add_executable(evmone-unittests)
target_sources(
    evmone-unittests PRIVATE
    analysis_test.cpp
    baseline_analysis_test.cpp
    blockchaintest_loader_test.cpp
    blockchaintest_runner_test.cpp
    bytecode_test.cpp
    create_address_test.cpp
    ecc_reference.hpp
    evm_fixture.cpp
    evm_fixture.hpp
    evm_test.cpp
    evm_calls_test.cpp
    evm_control_flow_test.cpp
    evm_eip2929_test.cpp
    evm_eip3198_basefee_test.cpp
    evm_eip3855_push0_test.cpp
    evm_eip3860_initcode_test.cpp
    evm_eip4844_blobhash_test.cpp
    evm_eip7516_blobbasefee_test.cpp
    evm_eip7843_slotnum_test.cpp
    evm_eip7939_clz_test.cpp
    evm_eip8024_swapn_dupn_exchange_test.cpp
    evm_memory_test.cpp
    evm_state_test.cpp
    evm_storage_test.cpp
    evm_other_test.cpp
    evm_benchmark_test.cpp
    evm_undefined_instructions_test.cpp
    bn254_add_test.cpp
    bn254_from_bytes.cpp
    bn254_mul_test.cpp
    bn254_pairing_test.cpp
    ecc_msm_test.cpp
    modarith_test.cpp
    secp256k1_test.cpp
    evmone_test.cpp
    execution_state_test.cpp
    exportable_fixture.hpp
    exportable_fixture.cpp
    instructions_test.cpp
    jumpdest_analysis_test.cpp
    lru_cache_test.cpp
    precompiles_blake2b_test.cpp
    precompiles_bls_test.cpp
    precompiles_bn254_test.cpp
    precompiles_kzg_test.cpp
    precompiles_ripemd160_test.cpp
    precompiles_secp256r1_test.cpp
    precompiles_sha256_test.cpp
    precompiles_expmod_test.cpp
    state_authorization_test.cpp
    state_block_test.cpp
    state_bloom_filter_test.cpp
    state_deposit_requests_test.cpp
    state_difficulty_test.cpp
    state_mpt_hash_test.cpp
    state_mpt_test.cpp
    state_precompiles_test.cpp
    state_rlp_decode_test.cpp
    state_rlp_test.cpp
    state_system_call_test.cpp
    state_transition.hpp
    state_transition.cpp
    state_transition_block_test.cpp
    state_transition_call_test.cpp
    state_transition_create_test.cpp
    state_transition_eip7702_test.cpp
    state_transition_eip7778_block_gas_test.cpp
    state_transition_eip8037_state_gas_test.cpp
    state_transition_extcode_test.cpp
    state_transition_selfdestruct_test.cpp
    state_transition_snippets_test.cpp
    state_transition_touch_test.cpp
    state_transition_trace_test.cpp
    state_transition_transient_storage_test.cpp
    state_transition_tx_test.cpp
    state_tx_test.cpp
    statediff_export_test.cpp
    statetest_loader_block_info_test.cpp
    statetest_loader_test.cpp
    statetest_loader_tx_test.cpp
    statetest_logs_hash_test.cpp
    statetest_runner_test.cpp
    statetest_withdrawals_test.cpp
    test_collector_test.cpp
    test_driver_test.cpp
    test_report_test.cpp
    tooling_run_test.cpp
    tooling_t8n_test.cpp
    tracing_test.cpp
    vm_fixture.hpp
)
target_link_libraries(evmone-unittests PRIVATE evmone evmone::experimental evmone::precompiles evmone::state evmone::testutils blst::blst GTest::gtest GTest::gtest_main)
target_include_directories(evmone-unittests PRIVATE ${evmone_private_include_dir})
if(NOT CMAKE_CXX_CLANG_TIDY)
    target_precompile_headers(
        evmone-unittests PRIVATE
        <intx/intx.hpp>
        <evmc/evmc.hpp>
        <evmc/hex.hpp>
        <gtest/gtest.h>
    )
endif()

gtest_discover_tests(
    evmone-unittests
    TEST_PREFIX ${PROJECT_NAME}/unittests/
    PROPERTIES
    ENVIRONMENT LLVM_PROFILE_FILE=${PROJECT_BINARY_DIR}/unittests-%p.profraw
)

# Build the tests that inline the Montgomery kernels as evmone_precompiles: without the frame pointer, so
# that the kernels have rbp as the 15th general-purpose register, and with optimizations also in
# Debug builds, without which GCC finds no registers for them. The precompiled header, built
# without optimizations, does not fit then.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$" AND NOT " ${CMAKE_CXX_FLAGS} " MATCHES " -pg ")
    set_source_files_properties(
        ecc_msm_test.cpp modarith_test.cpp PROPERTIES
        COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-fomit-frame-pointer>;$<$<AND:$<CONFIG:Debug>,$<CXX_COMPILER_ID:GNU,Clang,AppleClang>>:-O1>"
        SKIP_PRECOMPILE_HEADERS ON
    )
endif()

# Provide the project version to selected source files.
set_source_files_properties(
    evmone_test.cpp
    main.cpp
    PROPERTIES COMPILE_DEFINITIONS PROJECT_VERSION="${PROJECT_VERSION}"
)
