// Correctness test: kernel vs. reference on edge cases, structured and random inputs < p.
#include "common.hpp"
#include <cstdio>
#include <random>
#include <vector>

static bool lt_p(const U256& a)
{
    for (int i = 3; i >= 0; --i)
        if (a.w[i] != P.w[i])
            return a.w[i] < P.w[i];
    return false;
}

extern "C" int abi_check(U256* r, const U256* x, const U256* y) noexcept;

int main(int argc, char** argv)
{
    {
        // Callee-saved registers and rsp preserved, rax = result pointer.
        U256 r, x{{1, 2, 3, 4}}, y{{5, 6, 7, 8}};
        if (const int bad = abi_check(&r, &x, &y); bad != 0)
            return std::printf("ABI violation: %d\n", bad), 3;
    }
    const long n = argc > 1 ? std::atol(argv[1]) : 20'000'000;
    std::mt19937_64 rng{12345};
    const uint64_t specials[] = {0, 1, 2, 0xffffffff, 0x100000000, 0x7fffffffffffffff,
        0x8000000000000000, 0xfffffffffffffffe, 0xffffffffffffffff, 0xffffffff00000000,
        0xffffffff00000001, 0x00000000fffffffe};
    std::vector<U256> edge = {{{0, 0, 0, 0}}, {{1, 0, 0, 0}},
        {{P.w[0] - 1, P.w[1], P.w[2], P.w[3]}}, {{P.w[0] - 2, P.w[1], P.w[2], P.w[3]}},
        {{1, 0xffffffff00000000, 0xffffffffffffffff, 0x00000000fffffffe}},  // R mod p
        {{3, 0xfffffffbffffffff, 0xfffffffffffffffe, 0x00000004fffffffd}},  // R² mod p
        {{0, 0, 0, 0x8000000000000000}}, {{~0ull, ~0ull, ~0ull, 0xffffffff00000000}}};
    for (const auto& a : edge)
        if (!lt_p(a))
            return std::puts("bad edge"), 2;

    long fails = 0;
    auto check = [&](const U256& x, const U256& y) {
        const auto r = p256_mul_mont(x, y, P, 1);
        const auto e = ref_mul_mont(x, y);
        if (!(r == e) && fails++ < 5)
            std::printf("FAIL x=%016lx%016lx%016lx%016lx y=%016lx%016lx%016lx%016lx\n", x.w[3],
                x.w[2], x.w[1], x.w[0], y.w[3], y.w[2], y.w[1], y.w[0]);
    };
    for (const auto& a : edge)
        for (const auto& b : edge)
            check(a, b);
    auto structured = [&] {
        U256 a;
        do
            for (auto& w : a.w)
                w = (rng() & 3) ? specials[rng() % std::size(specials)] : rng();
        while (!lt_p(a));
        return a;
    };
    auto random = [&] {
        U256 a;
        do
            for (auto& w : a.w)
                w = rng();
        while (!lt_p(a));
        return a;
    };
    for (long i = 0; i < n; ++i)
    {
        check(structured(), structured());
        check(random(), random());
        check(structured(), random());
    }
    // Band p ≤ t < 2²⁵⁶ (and its edges) of the pre-subtraction value t, which random inputs hit
    // with probability ~2⁻³²: x = −R mod p = 2p − 2²⁵⁶ and y = p − k give t = p + k exactly.
    const U256 neg_r{{0xfffffffffffffffe, 0x00000001ffffffff, 0, 0xfffffffe00000002}};
    auto p_minus = [](const U256& k) {
        U256 y;
        unsigned __int128 b = 0;
        for (int j = 0; j < 4; ++j)
        {
            const auto d = (unsigned __int128)P.w[j] - k.w[j] - b;
            y.w[j] = uint64_t(d);
            b = uint64_t(d >> 64) & 1;
        }
        return y;
    };
    auto check_band = [&](const U256& k) {
        const auto y = p_minus(k);
        check(neg_r, y);
        check(y, neg_r);
    };
    // 2²⁵⁶ − p = [1, 0xffffffff00000000, −1, 0xfffffffe]: k around it gives t around 2²⁵⁶.
    for (uint64_t d = 0; d < 8; ++d)
    {
        check_band({{d, 0, 0, 0}});
        check_band({{d - 4, 0xffffffff00000000 - (d < 4), ~0ull, 0xfffffffe}});
    }
    for (long i = 0; i < n; ++i)
        check_band({{rng(), rng(), rng(), rng() & 3}});  // k < 2²²⁶: both sides of 2²⁵⁶
    // Chains: results feed back as inputs (the distribution of real Montgomery values).
    U256 a = random(), b = random();
    for (long i = 0; i < n; ++i)
    {
        const auto c = ref_mul_mont(a, b);
        check(a, b);
        a = b;
        b = c;
    }
    std::printf("%s: %ld failures in %ld checks\n", fails ? "FAILED" : "OK", fails, 6 * n + 96);
    return fails != 0;
}
