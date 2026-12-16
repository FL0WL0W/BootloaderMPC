#include <stddef.h>

extern "C" void* memcpy(void* destination, const void* source, size_t length)
{
    auto* out = static_cast<volatile unsigned char*>(destination);
    const auto* in = static_cast<const unsigned char*>(source);
    for (size_t i = 0; i < length; ++i) out[i] = in[i];
    return destination;
}

extern "C" void* memset(void* destination, int value, size_t length)
{
    auto* out = static_cast<volatile unsigned char*>(destination);
    for (size_t i = 0; i < length; ++i) out[i] = static_cast<unsigned char>(value);
    return destination;
}
