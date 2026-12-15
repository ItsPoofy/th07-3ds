#pragma once
#include <cstdint>
#include <cstring>
namespace CtrTexture
{
constexpr std::uint32_t TexelOffset(std::uint32_t x, std::uint32_t y, std::uint32_t width)
{
    std::uint32_t morton = 0;
    for (std::uint32_t bit = 0; bit < 3; bit++)
    {
        morton |= ((x >> bit) & 1) << (2 * bit) | ((y >> bit) & 1) << (2 * bit + 1);
    }
    return ((y >> 3) * (width >> 3) + (x >> 3)) * 64 + morton;
}

inline void WriteRgbaTileRow(std::uint32_t *destination, const std::uint8_t *rgba, unsigned width)
{
    // The caller supplies the row's Y bits. Each 8x8 tile repeats the same X offsets.
    for (unsigned x = 0; x < width; x += 8)
    {
        for (unsigned column = 0; column < 8; column++)
        {
            std::uint32_t pixel;
            std::memcpy(&pixel, rgba + (x + column) * 4, sizeof(pixel));
            destination[x * 8 + TexelOffset(column, 0, 8)] = __builtin_bswap32(pixel);
        }
    }
}
} // namespace CtrTexture
