# evmone: Ethereum Virtual Machine
# Copyright 2024 The evmone Authors.
# Licensed under the Apache License, Version 2.0. See the LICENSE file.

set(CMAKE_C_COMPILER clang)
set(CMAKE_CXX_COMPILER clang++)

# Bounded iterators extend the hardening checks to iterators, not only
# operator[] and similar accessors.
# _LIBCPP_ABI_BOUNDED_ITERATORS_IN_STRING is deliberately not enabled: the
# libc++ library itself must be built with it, otherwise linking fails on
# basic_string::insert(__bounded_iter<char const*>, char).
set(bounded_iterators_flags "-D_LIBCPP_ABI_BOUNDED_ITERATORS -D_LIBCPP_ABI_BOUNDED_ITERATORS_IN_VECTOR -D_LIBCPP_ABI_BOUNDED_ITERATORS_IN_STD_ARRAY -D_LIBCPP_ABI_BOUNDED_UNIQUE_PTR")

set(CMAKE_CXX_FLAGS_INIT "-stdlib=libc++ -D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_DEBUG ${bounded_iterators_flags} -D_LIBCPP_REMOVE_TRANSITIVE_INCLUDES=1 -fsanitize-ignorelist=${CMAKE_CURRENT_LIST_DIR}/clang-libcxx-debug.ignorelist")

# These are ABI macros, so the Hunter packages (GTest) must be built with
# them too. Hunter's toolchain id does not see -D flags, so give these
# packages their own toolchain id; otherwise a package cached for another
# libc++ configuration gets reused, which violates the ODR.
set(HUNTER_TOOLCHAIN_UNDETECTABLE_ID "${bounded_iterators_flags}")

