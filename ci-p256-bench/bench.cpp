// Latency (dependent chain) and throughput (4 independent chains) of all P-256 Montgomery
// multiplication kernels (kernels.inc) in one process, measured round-robin from the same call
// site. Cycles come from perf_event_open when available, otherwise from the TSC converted to
// core cycles by a calibration loop of dependent adds (1 cycle each) run in every round.
#include "common.hpp"
#include <algorithm>
#include <cstdlib>
#include <cpuid.h>
#include <cstdio>
#include <cstring>
#include <linux/perf_event.h>
#include <new>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <vector>
#include <x86intrin.h>

using Fn = U256 (*)(const U256&, const U256&, const U256&, uint64_t) noexcept;

extern "C" {
#define K(n) U256 k_##n(const U256&, const U256&, const U256&, uint64_t) noexcept;
#include "kernels.inc"
#undef K
}

struct Kernel
{
    const char* name;
    Fn fn;
};
static const Kernel kernels[] = {
#define K(n) {#n, k_##n},
#include "kernels.inc"
#undef K
};
constexpr int NK = std::size(kernels);

static Fn volatile fn;

[[gnu::always_inline]] inline void call(U256* out, const U256& x, const U256& y) noexcept
{
    new (out) U256(fn(x, y, P, 1));
}

[[gnu::noinline]] static void lat_loop(U256& a, const U256& b, long n) noexcept
{
    U256 t;
    for (long i = 0; i < n; i += 2)
    {
        call(&t, a, b);
        call(&a, t, b);
    }
}

[[gnu::noinline]] static void thr_loop(U256* c, const U256& b, long n) noexcept
{
    U256 d[4];
    for (long i = 0; i < n / 4; i += 2)
    {
        for (int j = 0; j < 4; ++j)
            call(&d[j], c[j], b);
        for (int j = 0; j < 4; ++j)
            call(&c[j], d[j], b);
    }
}

#define A1 "add %0, %0\n\t"
#define A5 A1 A1 A1 A1 A1
#define A25 A5 A5 A5 A5 A5
constexpr int CAL_ADDS = 50;
[[gnu::noinline]] static void cal_loop(long iters) noexcept
{
    uint64_t x = 1;
    asm volatile(".p2align 5\n1:\n\t" A25 A25 "dec %1\n\tjnz 1b" : "+r"(x), "+r"(iters));
}

static int perf_fd = -1;

static int open_counter(uint64_t config, int group)
{
    perf_event_attr a{};
    a.size = sizeof(a);
    a.type = PERF_TYPE_HARDWARE;
    a.config = config;
    a.disabled = group == -1;
    a.exclude_kernel = 1;
    a.exclude_hv = 1;
    a.read_format = PERF_FORMAT_GROUP;
    return int(syscall(SYS_perf_event_open, &a, 0, -1, group, 0));
}

struct Sample
{
    double ticks, cycles, insns;  // cycles, insns: −1 without perf
};

template <typename F>
static Sample measure(F f)
{
    if (perf_fd >= 0)
    {
        ioctl(perf_fd, PERF_EVENT_IOC_RESET, PERF_IOC_FLAG_GROUP);
        ioctl(perf_fd, PERF_EVENT_IOC_ENABLE, PERF_IOC_FLAG_GROUP);
    }
    _mm_lfence();
    const auto t0 = __rdtsc();
    _mm_lfence();
    f();
    _mm_lfence();
    const auto t1 = __rdtsc();
    Sample s{double(t1 - t0), -1, -1};
    if (perf_fd >= 0)
    {
        ioctl(perf_fd, PERF_EVENT_IOC_DISABLE, PERF_IOC_FLAG_GROUP);
        uint64_t buf[3] = {};
        if (read(perf_fd, buf, sizeof(buf)) >= 16)
        {
            s.cycles = double(buf[1]);
            s.insns = buf[0] >= 2 ? double(buf[2]) : -1;
        }
    }
    return s;
}

static double median(std::vector<double> v)
{
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

static double min(const std::vector<double>& v)
{
    return *std::min_element(v.begin(), v.end());
}

int main(int argc, char** argv)
{
    const int rounds = argc > 1 ? std::atoi(argv[1]) : 40;
    constexpr long N = 100'000;
    constexpr long CAL_ITERS = 100'000;

    char brand[49] = {};
    for (unsigned i = 0; i < 3; ++i)
    {
        unsigned r[4];
        __get_cpuid(0x80000002 + i, &r[0], &r[1], &r[2], &r[3]);
        std::memcpy(brand + 16 * i, r, 16);
    }
    char* cpu = brand;
    while (*cpu == ' ')
        ++cpu;
    unsigned eax, ebx, ecx, edx;
    __get_cpuid(1, &eax, &ebx, &ecx, &edx);
    const unsigned family = ((eax >> 8) & 0xf) + ((eax >> 20) & 0xff);
    const unsigned model = ((eax >> 4) & 0xf) | ((eax >> 12) & 0xf0);
    const bool hypervisor = (ecx >> 31) & 1;

    perf_fd = std::getenv("BENCH_TSC") ? -1 : open_counter(PERF_COUNT_HW_CPU_CYCLES, -1);
    if (perf_fd >= 0)
    {
        open_counter(PERF_COUNT_HW_INSTRUCTIONS, perf_fd);
        // Verify the counter counts: a disabled or virtualized-away PMU reads 0.
        const auto s = measure([] { cal_loop(1000); });
        if (s.cycles < 1000 * CAL_ADDS / 2)
        {
            close(perf_fd);
            perf_fd = -1;
        }
    }
    const char* mode = perf_fd >= 0 ? "perf" : "tsc";
    std::printf("CPU\t%s\tfamily=%#x model=%#x hypervisor=%d mode=%s\n", cpu, family, model,
        hypervisor, mode);

    const U256 a0{{0x1234567890abcdef, 0xfedcba0987654321, 0x0f1e2d3c4b5a6978, 0x7a6b5c4d3e2f1a0b}};
    const U256 b{{0x9abcdef012345678, 0x1111222233334444, 0x5555666677778888, 0x99990000aaaabbbb}};

    // Same results from every kernel (except null) on the benchmark chains.
    for (const auto& k : kernels)
    {
        fn = k.fn;
        U256 a = a0;
        lat_loop(a, b, 1000);
        U256 c[4] = {a0, b, a0, b};
        thr_loop(c, b, 1000);
        std::printf("CHECK\t%s\t%016lx %016lx\n", k.name, a.w[0] ^ a.w[3], c[0].w[0] ^ c[3].w[3]);
    }

    std::vector<double> cal_ratio;  // TSC ticks per core cycle
    std::vector<double> cal_perf;   // perf cycles per add
    std::vector<double> lat_tsc[NK], thr_tsc[NK], lat_cyc[NK], thr_cyc[NK], insns[NK];
    for (int r = -2; r < rounds; ++r)  // 2 warm-up rounds
    {
        const auto cal = measure([] { cal_loop(CAL_ITERS); });
        const double ratio = cal.ticks / (CAL_ITERS * CAL_ADDS);
        if (r >= 0)
        {
            cal_ratio.push_back(ratio);
            cal_perf.push_back(cal.cycles / (CAL_ITERS * CAL_ADDS));
        }
        for (int i = 0; i < NK; ++i)
        {
            const int k = (i + r + 2) % NK;  // rotate the order
            fn = kernels[k].fn;
            U256 a = a0;
            const auto l = measure([&] { lat_loop(a, b, N); });
            U256 c[4] = {a0, b, a0, b};
            const auto t = measure([&] { thr_loop(c, b, N); });
            if (r < 0)
                continue;
            lat_tsc[k].push_back(l.ticks / ratio / N);
            thr_tsc[k].push_back(t.ticks / ratio / N);
            lat_cyc[k].push_back(l.cycles / N);
            thr_cyc[k].push_back(t.cycles / N);
            insns[k].push_back(l.insns / N);
        }
    }

    std::printf("CAL\tticks/cycle med=%.3f min=%.3f max=%.3f perf_cycles/add med=%.3f\n",
        median(cal_ratio), min(cal_ratio), *std::max_element(cal_ratio.begin(), cal_ratio.end()),
        median(cal_perf));
    std::printf("#\tkernel\tlat_med\tlat_min\tthr_med\tthr_min\ttsc_lat_med\ttsc_thr_med\tinsns\n");
    for (int k = 0; k < NK; ++k)
    {
        const bool p = perf_fd >= 0;
        const auto& L = p ? lat_cyc[k] : lat_tsc[k];
        const auto& T = p ? thr_cyc[k] : thr_tsc[k];
        std::printf("RESULT\t%s\t%.1f\t%.1f\t%.1f\t%.1f\t%.1f\t%.1f\t%.1f\n", kernels[k].name,
            median(L), min(L), median(T), min(T), median(lat_tsc[k]), median(thr_tsc[k]),
            median(insns[k]));
    }
}
