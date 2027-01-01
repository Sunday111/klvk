#include "decoder.hpp"

namespace klvk
{
namespace image
{
namespace
{
struct Layout
{
    u32 channels;
    u32 bytes;
};
Layout Describe(PixelFormat format)
{
    using enum PixelFormat;
    switch (format)
    {
    case R8:
        return {.channels = 1, .bytes = 1};
    case RG8:
        return {.channels = 2, .bytes = 1};
    case RGB8:
        return {.channels = 3, .bytes = 1};
    case RGBA8:
        return {.channels = 4, .bytes = 1};
    case R16:
        return {.channels = 1, .bytes = 2};
    case RG16:
        return {.channels = 2, .bytes = 2};
    case RGB16:
        return {.channels = 3, .bytes = 2};
    case RGBA16:
        return {.channels = 4, .bytes = 2};
    }
    throw InvalidImage{};
}

DecodedImage Parse(Bytes bytes, Request request)
{
    Require(!bytes.empty());
    Reader in{bytes};
    if (StartsWith(bytes, "\x89PNG\r\n\x1a\n")) return Png(in, request);
    if (StartsWith(bytes, "\xff\xd8")) return Jpeg(in, request);
    if (StartsWith(bytes, "P6")) return Ppm(in, request);
    throw InvalidImage{};
}

DecodedImage Convert(const DecodedImage& source, PixelFormat format, Request request)
{
    const auto from = Describe(source.format);
    const auto to = Describe(format);
    auto output = request.Create(source.size, format);
    auto* dst = output.pixels.data();
    for (size_t offset = 0; offset < source.pixels.size(); offset += from.channels * from.bytes)
    {
        const auto* src = source.pixels.data() + offset;
        const auto sample = [&](u32 c) -> u32
        {
            if (from.bytes == 1) return src[c] * 257u;
            u16 value = 0;
            std::memcpy(&value, src + 2 * c, sizeof(value));
            return value;
        };
        const auto red = sample(0);
        const auto green = from.channels >= 3 ? sample(1) : red;
        const auto blue = from.channels >= 3 ? sample(2) : red;
        const auto alpha = from.channels % 2 == 0 ? sample(from.channels - 1) : 65535u;
        const auto emit = [&](u32 value)
        {
            if (to.bytes == 1)
            {
                *dst = static_cast<u8>((value + 128) / 257);
            }
            else
            {
                Store16(dst, static_cast<u16>(value));
            }
            dst += to.bytes;
        };
        if (to.channels < 3)
        {
            emit((299 * red + 587 * green + 114 * blue + 500) / 1000);
        }
        else
        {
            emit(red);
            emit(green);
            emit(blue);
        }
        if (to.channels % 2 == 0) emit(alpha);
    }
    return output;
}
}  // namespace
}  // namespace image

edt::u32 BytesPerPixel(PixelFormat format)
{
    const auto layout = image::Describe(format);
    return layout.channels * layout.bytes;
}

std::optional<ImageInfo> ReadImageInfo(image::Bytes encoded)
{
    try
    {
        return image::Parse(encoded, {.info_only = true, .limits = {std::numeric_limits<edt::u64>::max()}});
    }
    catch (const image::InvalidImage&)
    {
        return std::nullopt;
    }
}

std::optional<DecodedImage>
DecodeImage(image::Bytes encoded, std::optional<PixelFormat> format, ImageDecodeLimits limits)
{
    try
    {
        const image::Request request{.info_only = false, .limits = limits};
        auto result = image::Parse(encoded, request);
        if (format && *format != result.format) return image::Convert(result, *format, request);
        return result;
    }
    catch (const image::InvalidImage&)
    {
        return std::nullopt;
    }
}
}  // namespace klvk
