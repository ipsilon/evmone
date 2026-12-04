#pragma once
#include <cstdint>

struct U256
{
    uint64_t w[4];
    friend bool operator==(const U256&, const U256&) = default;
};

extern "C" U256 p256_mul_mont(const U256& x, const U256& y, const U256& m, uint64_t m_inv) noexcept;

inline constexpr U256 P{{~uint64_t{0}, 0x00000000ffffffff, 0, 0xffffffff00000001}};

/// Reference: portable CIOS Montgomery multiplication (m_inv = 1 for P-256).
inline U256 ref_mul_mont(const U256& x, const U256& y) noexcept
{
    using u128 = unsigned __int128;
    uint64_t t[6] = {};
    for (int i = 0; i < 4; ++i)
    {
        uint64_t c = 0;
        for (int j = 0; j < 4; ++j)
        {
            const u128 s = u128{x.w[j]} * y.w[i] + t[j] + c;
            t[j] = uint64_t(s);
            c = uint64_t(s >> 64);
        }
        u128 s = u128{t[4]} + c;
        t[4] = uint64_t(s);
        t[5] = uint64_t(s >> 64);
        const uint64_t q = t[0];  // m_inv = 1
        c = uint64_t((u128{q} * P.w[0] + t[0]) >> 64);
        for (int j = 1; j < 4; ++j)
        {
            s = u128{q} * P.w[j] + t[j] + c;
            t[j - 1] = uint64_t(s);
            c = uint64_t(s >> 64);
        }
        s = u128{t[4]} + c;
        t[3] = uint64_t(s);
        t[4] = t[5] + uint64_t(s >> 64);
    }
    uint64_t d[4];
    uint64_t b = 0;
    for (int j = 0; j < 4; ++j)
    {
        const u128 s = u128{t[j]} - P.w[j] - b;
        d[j] = uint64_t(s);
        b = uint64_t(s >> 64) & 1;
    }
    const bool lt = t[4] < b;  // t < p
    return lt ? U256{{t[0], t[1], t[2], t[3]}} : U256{{d[0], d[1], d[2], d[3]}};
}
