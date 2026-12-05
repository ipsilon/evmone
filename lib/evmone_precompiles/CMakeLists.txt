# evmone: Fast Ethereum Virtual Machine implementation
# Copyright 2023 The evmone Authors.
# SPDX-License-Identifier: Apache-2.0

include(blst)

add_library(evmone_precompiles STATIC)
add_library(evmone::precompiles ALIAS evmone_precompiles)
target_link_libraries(evmone_precompiles PUBLIC evmc::evmc_cpp intx::intx PRIVATE blst::blst)
target_compile_features(evmone_precompiles PUBLIC cxx_std_23)
target_include_directories(evmone_precompiles INTERFACE ..)
target_sources(
    evmone_precompiles PRIVATE
    blake2b.hpp
    blake2b.cpp
    bls.hpp
    bls.cpp
    bn254.hpp
    bn254.cpp
    ecc.hpp
    hash_types.h
    int_bytes.hpp
    keccak.h
    keccak.hpp
    keccak.cpp
    pairing/bn254/fields.hpp
    pairing/bn254/pairing.cpp
    pairing/bn254/utils.hpp
    pairing/field_template.hpp
    modarith.hpp
    modexp.hpp
    modexp.cpp
    mul_mont.cpp
    mulmod.hpp
    mulmod.cpp
    ripemd160.hpp
    ripemd160.cpp
    secp256k1.hpp
    secp256k1.cpp
    secp256r1.hpp
    secp256r1.cpp
    sha256.hpp
    sha256.cpp
    kzg.hpp
    kzg.cpp
    kzg_precomputed_lines.hpp
    kzg_precomputed_lines.cpp
)

# Enable optimizations in the cryptography code also in Debug builds, otherwise it is very slow.
target_compile_options(
    evmone_precompiles PRIVATE
    $<$<AND:$<CONFIG:Debug>,$<CXX_COMPILER_ID:GNU,Clang,AppleClang>>:-O1>
)

# GCC 15 clones ModArith::mul for the constant Fp arithmetic and does not inline the clone.
# Whether the hot Fq2 multiplication calls it depends on the size of the whole file, so
# unrelated changes move the pairing performance by up to 4% (#1836). Do not clone.
# TODO: Revisit this, and raising inline-unit-growth, once the pairing code is stable.
set_source_files_properties(
    pairing/bn254/pairing.cpp PROPERTIES
    COMPILE_OPTIONS $<$<CXX_COMPILER_ID:GNU>:-fno-ipa-cp-clone>
)

# Build without the frame pointer on x86-64, so that asm can take rbp as the 15th general-purpose
# register. Profiling with -pg needs the frame pointer.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$" AND NOT " ${CMAKE_CXX_FLAGS} " MATCHES " -pg ")
    target_compile_options(
        evmone_precompiles PRIVATE $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-fomit-frame-pointer>
    )
    if(COVERAGE)
        # Clang's coverage instrumentation makes the scheduler hold the result pointer of the P-256
        # kernel in its argument register, which leaves the asm of the kernel one register short.
        # EVMONE_COVERAGE keeps the kernels from being inlined into other code.
        set(no_coverage -fno-profile-instr-generate -fno-coverage-mapping -fno-coverage-mcdc)
        set_source_files_properties(
            mul_mont.cpp
            PROPERTIES COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:Clang,AppleClang>:${no_coverage}>"
        )
        target_compile_definitions(evmone_precompiles PRIVATE EVMONE_COVERAGE)
    endif()
endif()

# EXPERIMENT: the literal table of the odd multiples of G exceeds Clang's default constexpr steps.
set_source_files_properties(
    secp256r1.cpp PROPERTIES COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:Clang,AppleClang>:-fconstexpr-steps=67108864>"
)
