#pragma once

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <string_view>

#include "klvk/image/image_decoder.hpp"

namespace klvk::image
{
using edt::u16;
using edt::u32;
using edt::u64;
using edt::u8;
using Bytes = std::span<const u8>;

struct InvalidImage
{
};
inline void Require(bool valid)
{
    if (!valid) throw InvalidImage{};
}

inline bool StartsWith(Bytes bytes, std::string_view prefix)
{
    return bytes.size() >= prefix.size() && std::memcmp(bytes.data(), prefix.data(), prefix.size()) == 0;
}

struct Reader
{
    Bytes data;

    Bytes Take(size_t count)
    {
        Require(count <= data.size());
        auto result = data.first(count);
        data = data.subspan(count);
        return result;
    }
    u8 Byte() { return Take(1)[0]; }
    u16 Big16()
    {
        auto b = Take(2);
        return static_cast<u16>((b[0] << 8) | b[1]);
    }
    u32 Big32()
    {
        const u32 high = Big16();
        return (high << 16) | Big16();
    }
};

struct Request
{
    bool info_only{};
    ImageDecodeLimits limits;

    [[nodiscard]] DecodedImage Create(edt::Vec2<u32> size, PixelFormat format) const
    {
        Require(size.x() && size.y());
        DecodedImage result{{.size = size, .format = format}, {}};
        const u64 count = u64{size.x()} * size.y();
        const auto stride = BytesPerPixel(format);
        Require(count <= limits.max_pixels && count <= result.pixels.max_size() / stride);
        if (!info_only) result.pixels.resize(count * stride);
        return result;
    }
};

inline void Store16(u8* p, u16 value)
{
    std::memcpy(p, &value, sizeof(value));
}

DecodedImage Png(Reader in, Request request);
DecodedImage Jpeg(Reader in, Request request);
DecodedImage Ppm(Reader in, Request request);
}  // namespace klvk::image
