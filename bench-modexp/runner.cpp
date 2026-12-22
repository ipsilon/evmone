// runner <rounds> <seed> <case,case,...> <lib.so>...
// case = words:tz:expbits:expkind[:basewords], expkind r = random, d = all ones, s = only the top and bottom bit set,
// p = only the top bit set. Measures user cycles and other counters of modexp_entry() of each library on the same fresh
// random inputs, interleaved. Checks that all libraries return the same results.
// Output per case and library: case,lib,cycles_median,cycles_min,instructions,uops,branch_misses,stli
#include <dlfcn.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <sstream>
#include <string>
#include <vector>
using Entry = void (*)(const uint8_t*, size_t, const uint8_t*, size_t, const uint8_t*, size_t, uint8_t*) noexcept;
using Bytes = std::vector<uint8_t>;
static double now() { return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
struct Input { Bytes b, e, m; };
struct Case { std::string name; int words, tz, bits; char kind; int bw; };
Input make(const Case& c, std::mt19937_64& g)
{
    // Modulus: words*64 bits with the top bit set, tz trailing zero bits. Big-endian bytes.
    Input in;
    in.m.resize(static_cast<size_t>(c.words) * 8);
    for (auto& x : in.m) x = static_cast<uint8_t>(g());
    in.m[0] |= 0x80;
    int tz = c.tz;
    for (size_t i = in.m.size(); tz > 0 && i-- > 0; tz -= 8)
    {
        if (tz >= 8) in.m[i] = 0;
        else { in.m[i] = static_cast<uint8_t>((in.m[i] | 1) << tz); }
    }
    if (c.tz % 8 == 0) in.m[in.m.size() - 1 - static_cast<size_t>(c.tz) / 8] |= 1;
    in.b.resize(static_cast<size_t>(c.bw) * 8);
    for (auto& x : in.b) x = static_cast<uint8_t>(g());
    const auto nb = static_cast<size_t>((c.bits + 7) / 8);
    in.e.resize(nb);
    for (auto& x : in.e) x = c.kind == 'r' ? static_cast<uint8_t>(g()) : (c.kind == 'd' || c.kind == 'A') ? 0xff : 0;
    const int top = (c.bits - 1) % 8;
    in.e[0] = static_cast<uint8_t>((in.e[0] & ((1 << (top + 1)) - 1)) | (1 << top));
    if (c.kind == 's') in.e[nb - 1] |= 1;
    if (c.kind == 'q') { in.b.back() |= 1; for (auto& x : in.e) x = static_cast<uint8_t>(g()); in.e[0] |= 0x80; }
    if (c.kind == 'A') { for (auto& x : in.b) x = 0xff; for (auto& x : in.m) if (x != 0 && &x != &in.m[0]) x = 0xff; }
    return in;
}
int main(int argc, char** argv)
{
    if (argc < 5) { fprintf(stderr, "usage\n"); return 2; }
    // Shift the stack of everything below by STACKPAD bytes.
    const auto* sp = getenv("STACKPAD");
    auto* volatile pad = static_cast<char*>(__builtin_alloca(sp != nullptr ? strtoul(sp, nullptr, 10) + 16 : 16));
    pad[0] = 1;
    const int rounds = atoi(argv[1]);
    const auto seed = strtoull(argv[2], nullptr, 0);
    std::vector<Case> cases;
    std::stringstream ss{argv[3]};
    for (std::string t; std::getline(ss, t, ',');)
    {
        Case c{t, 0, 0, 0, 'r', 0};
        const int k = sscanf(t.c_str(), "%d:%d:%d:%c:%d", &c.words, &c.tz, &c.bits, &c.kind, &c.bw);
        if (k < 4) { fprintf(stderr, "bad case %s\n", t.c_str()); return 2; }
        if (k == 4) c.bw = c.words;
        cases.push_back(c);
    }
    std::vector<Entry> libs;
    for (int i = 4; i < argc; ++i)
    {
        auto* h = dlopen(argv[i], RTLD_NOW | RTLD_LOCAL);
        if (h == nullptr) { fprintf(stderr, "%s\n", dlerror()); return 2; }
        libs.push_back(reinterpret_cast<Entry>(dlsym(h, "modexp_entry")));
    }
    const auto nl = libs.size();
    int rc = 0, mism = 0;
    for (size_t ci = 0; ci < cases.size(); ++ci)
    {
        const auto& c = cases[ci];
        const double muls = c.kind == 'r' ? c.bits * 1.2 + 6 : c.kind == 'd' ? c.bits * 1.2 + 6 : c.bits + 6;
        const double est = muls * (2.0 * c.words * c.words * 1.2 + 60) + 3000;
        const auto k = static_cast<size_t>(std::clamp(4000000.0 / est, 1.0, 2048.0));
        std::mt19937_64 g{seed * 1000003 + ci};
        std::vector<std::vector<double>> cyc(nl);
        std::vector<Input> warm, in;
        for (size_t i = 0; i < 3; ++i) warm.push_back(make(c, g));
        for (int r = 0; r < rounds; ++r)
        {
            in.clear();
            for (size_t i = 0; i < k; ++i) in.push_back(make(c, g));
            std::vector<Bytes> ref;
            for (size_t j = 0; j < nl; ++j)
            {
                const auto l = (j + static_cast<size_t>(r)) % nl;
                const auto f = libs[l];
                std::vector<Bytes> out(k, Bytes(in[0].m.size()));
                Bytes w(in[0].m.size());
                for (const auto& x : warm) f(x.b.data(), x.b.size(), x.e.data(), x.e.size(), x.m.data(), x.m.size(), w.data());
                const auto t0 = now();
                for (size_t i = 0; i < k; ++i)
                    f(in[i].b.data(), in[i].b.size(), in[i].e.data(), in[i].e.size(), in[i].m.data(), in[i].m.size(), out[i].data());
                cyc[l].push_back((now() - t0) / static_cast<double>(k));
                if (ref.empty()) ref = out;
                else if (ref != out && (rc = 1) && ++mism <= 4) { fprintf(stderr, "MISMATCH case %s lib %s\n", c.name.c_str(), argv[4 + l]); }
            }
        }
        for (size_t l = 0; l < nl; ++l)
        {
            auto s = cyc[l];
            std::sort(s.begin(), s.end());
            printf("%s,%s,%.1f,%.1f\n", c.name.c_str(), argv[4 + l], s[s.size() / 2], s[0]);
        }
    }
    return rc;
}
