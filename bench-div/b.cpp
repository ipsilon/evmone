// Times udivrem and mulmod/addmod on random operands of the given word counts.
#include <intx/intx.hpp>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
#include <algorithm>
using namespace intx;
template <unsigned N, unsigned M> static void bench(const char* name, unsigned uw, unsigned dw, unsigned lz)
{
    std::mt19937_64 g{1};
    constexpr size_t K = 256;
    std::vector<intx::uint<N>> u(K); std::vector<intx::uint<M>> d(K);
    for (size_t k = 0; k < K; ++k)
    {
        for (unsigned i = 0; i < uw; ++i) u[k][i] = g();
        for (unsigned i = 0; i < dw; ++i) d[k][i] = g();
        d[k][dw - 1] = (d[k][dw - 1] | (1ull << 63)) >> lz;
    }
    double best = 1e9; uint64_t s = 0;
    for (int r = 0; r < 400; ++r)
    {
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t k = 0; k < K; ++k) { u[k][0] ^= s & 1; const auto q = udivrem(u[k], d[k]); s += q.quot[0] ^ q.rem[0]; }
        const std::chrono::duration<double, std::nano> t = std::chrono::steady_clock::now() - t0;
        best = std::min(best, t.count() / K);
    }
    volatile uint64_t sink = s; (void)sink;
    printf("%s %.3f\n", name, best);
}
int main()
{
    bench<256, 256>("256/64", 4, 1, 7); bench<256, 256>("256/128", 4, 2, 7); bench<256, 256>("256/192", 4, 3, 7);
    bench<256, 256>("256/256", 4, 4, 7); bench<512, 256>("512/192", 8, 3, 7); bench<512, 256>("512/256", 8, 4, 7);
    bench<512, 256>("512/256n", 8, 4, 0); bench<512, 512>("512/320", 8, 5, 7);
}
