#include <stddef.h>

#ifndef MPC_HAVE_PPC_MEMCPY
extern "C" void* memcpy(void* destination, const void* source, size_t length)
{
    auto* out = static_cast<volatile unsigned char*>(destination);
    const auto* in = static_cast<const unsigned char*>(source);
    for (size_t i = 0; i < length; ++i) out[i] = in[i];
    return destination;
}
#endif

extern "C" void* memset(void* destination, int value, size_t length)
{
    auto* out = static_cast<volatile unsigned char*>(destination);
    for (size_t i = 0; i < length; ++i) out[i] = static_cast<unsigned char>(value);
    return destination;
}
