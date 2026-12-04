#include <cpuid.h>
#include <cstdio>
#include <cstring>
int main()
{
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
    std::printf("CPU\t%s\tfamily=%#x model=%#x hypervisor=%d mode=e2e\n", cpu,
        ((eax >> 8) & 0xf) + ((eax >> 20) & 0xff), ((eax >> 4) & 0xf) | ((eax >> 12) & 0xf0),
        (ecx >> 31) & 1);
}
