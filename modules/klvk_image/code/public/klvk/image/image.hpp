#pragma once

#include <cstdint>
#include <vector>

#include "edt/math/matrix.hpp"

namespace klvk
{
enum class PixelFormat : std::uint8_t
{
    R8,
    RG8,
    RGB8,
    RGBA8,
    R16,
    RG16,
    RGB16,
    RGBA16
};

struct ImageInfo
{
    edt::Vec2<edt::u32> size{};
    PixelFormat format = PixelFormat::RGBA8;
};

struct DecodedImage : ImageInfo
{
    // Packed, top row first. Multi-byte components are in native byte order.
    std::vector<edt::u8> pixels;
};

[[nodiscard]] edt::u32 BytesPerPixel(PixelFormat format);
}  // namespace klvk
