#include "modexp.hpp"
#include <cstddef>
extern "C" __attribute__((visibility("default"))) void modexp_entry(const uint8_t* b, size_t bl,
    const uint8_t* e, size_t el, const uint8_t* m, size_t ml, uint8_t* out) noexcept;
void modexp_entry(const uint8_t* b, size_t bl, const uint8_t* e, size_t el, const uint8_t* m,
    size_t ml, uint8_t* out) noexcept
{
    evmone::crypto::modexp({b, bl}, {e, el}, {m, ml}, out);
}
