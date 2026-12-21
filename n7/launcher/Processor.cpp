// Build this probe without /arch:AVX. The game itself targets Haswell.
#include <intrin.h>
extern "C" __declspec(dllexport) int CheckProcessor() {
    int regs[4] = {};
    __cpuid(regs, 0);
    if (regs[0] < 7) return 0;
    __cpuidex(regs, 1, 0);
    const unsigned int features =
        (1u << 9) | (1u << 12) | (1u << 13) | (1u << 19) | (1u << 20) |
        (1u << 22) | (1u << 23) | (1u << 27) | (1u << 28) | (1u << 29);
    if ((regs[2] & features) != features || (_xgetbv(0) & 6) != 6) return 0;
    __cpuidex(regs, 7, 0);
    const unsigned int extended = (1u << 3) | (1u << 5) | (1u << 8);
    if ((regs[1] & extended) != extended) return 0;
    __cpuid(regs, 0x80000000u);
    if (unsigned(regs[0]) < 0x80000001u) return 0;
    __cpuid(regs, 0x80000001u);
    return (regs[2] & (1u << 5)) != 0;
}
