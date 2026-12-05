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
    mul_mont_p256.hpp
    mul_mont_p256.cpp
    modexp.hpp
    modexp.cpp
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

# Experiment: an external P-256 asm kernel (EXP_P256_ASM=<path to .S>), the asm building blocks
# (EXP_P256_ABS=<n>, see mul_mont_p256.cpp) and the alignment of the kernel (EXP_P256_ALIGN).
# Defined for mul_mont_p256.cpp only, so that a variant rebuilds one file.
set(exp_p256_defs "")
if(EXP_P256_ASM)
    enable_language(ASM)
    target_sources(evmone_precompiles PRIVATE ${EXP_P256_ASM})
    list(APPEND exp_p256_defs EXP_P256_ASM)
endif()
if(EXP_P256_ABS)
    list(APPEND exp_p256_defs EXP_P256_ABS=${EXP_P256_ABS})
endif()
if(EXP_P256_ALIGN)
    list(APPEND exp_p256_defs EXP_P256_ALIGN=${EXP_P256_ALIGN})
endif()
set_source_files_properties(mul_mont_p256.cpp PROPERTIES COMPILE_DEFINITIONS "${exp_p256_defs}")
