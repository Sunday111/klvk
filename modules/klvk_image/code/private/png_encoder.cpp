#include <zlib.h>

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <string_view>

#include "klvk/image/image_encoder.hpp"

namespace klvk
{
namespace
{
using edt::u32;
using edt::u64;
using edt::u8;

void AppendBigEndian(std::vector<u8>& output, u32 value)
{
    for (int shift : {24, 16, 8, 0}) output.push_back(static_cast<u8>(value >> shift));
}

void AppendChunk(std::vector<u8>& output, std::string_view name, std::span<const u8> data)
{
    AppendBigEndian(output, static_cast<u32>(data.size()));
    const auto start = output.size();
    output.insert(output.end(), name.begin(), name.end());
    output.insert(output.end(), data.begin(), data.end());
    const auto checksum = crc32(0, output.data() + start, static_cast<uInt>(data.size() + 4));
    AppendBigEndian(output, static_cast<u32>(checksum));
}

struct PngLayout
{
    u8 depth;
    u8 type;
};

std::optional<PngLayout> Layout(PixelFormat format)
{
    using enum PixelFormat;
    switch (format)
    {
    case R8:
        return PngLayout{.depth = 8, .type = 0};
    case RG8:
        return PngLayout{.depth = 8, .type = 4};
    case RGB8:
        return PngLayout{.depth = 8, .type = 2};
    case RGBA8:
        return PngLayout{.depth = 8, .type = 6};
    case R16:
        return PngLayout{.depth = 16, .type = 0};
    case RG16:
        return PngLayout{.depth = 16, .type = 4};
    case RGB16:
        return PngLayout{.depth = 16, .type = 2};
    case RGBA16:
        return PngLayout{.depth = 16, .type = 6};
    }
    return std::nullopt;
}

void FilterRow(std::span<u8> dest, std::span<const u8> row, std::span<const u8> above, size_t pixel)
{
    // Pick None, Sub or Up by the sum of absolute signed residuals.
    const auto cost = [](u8 v) -> u32
    {
        return std::min<u32>(v, 256u - v);
    };
    std::array<u64, 3> scores{};
    for (size_t i = 0; i < row.size(); ++i)
    {
        const u8 left = i < pixel ? 0 : row[i - pixel];
        scores[0] += cost(row[i]);
        scores[1] += cost(static_cast<u8>(row[i] - left));
        if (!above.empty()) scores[2] += cost(static_cast<u8>(row[i] - above[i]));
    }
    if (above.empty()) scores[2] = scores[0];
    const auto filter = static_cast<u8>(std::ranges::min_element(scores) - scores.begin());
    dest[0] = filter;
    for (size_t i = 0; i < row.size(); ++i)
    {
        u8 predictor = 0;
        if (filter == 1 && i >= pixel) predictor = row[i - pixel];
        if (filter == 2) predictor = above[i];
        dest[i + 1] = static_cast<u8>(row[i] - predictor);
    }
}
}  // namespace

std::optional<std::vector<u8>> EncodePng(const ImageInfo& info, std::span<const u8> pixels)
{
    const auto layout = Layout(info.format);
    const auto width = info.size.x(), height = info.size.y();
    if (!layout || !width || !height || width > 0x7fffffff || height > 0x7fffffff) return std::nullopt;
    const auto pixel = BytesPerPixel(info.format);
    const u64 count = u64{width} * height;
    if (count != pixels.size() / pixel || pixels.size() % pixel) return std::nullopt;
    const auto stride = size_t{width} * pixel;
    std::vector<u8> filtered;
    if (pixels.size() > filtered.max_size() - height || pixels.size() + height > std::numeric_limits<uLong>::max())
    {
        return std::nullopt;
    }
    filtered.resize(pixels.size() + height);
    std::vector<u8> current, previous;
    const bool swap = layout->depth == 16 && std::endian::native == std::endian::little;
    if (swap)
    {
        current.resize(stride);
        previous.resize(stride);
    }
    std::span<const u8> above;
    for (size_t y = 0; y < height; ++y)
    {
        auto row = pixels.subspan(y * stride, stride);
        if (swap)
        {
            for (size_t i = 0; i < stride; i += 2)
            {
                current[i] = row[i + 1];
                current[i + 1] = row[i];
            }
            row = current;
        }
        FilterRow(std::span(filtered).subspan(y * (stride + 1), stride + 1), row, above, pixel);
        above = row;
        if (swap) current.swap(previous);
    }
    const auto length = static_cast<uLong>(filtered.size());
    uLongf compressed_size = compressBound(length);
    if (compressed_size < length || compressed_size > filtered.max_size()) return std::nullopt;
    std::vector<u8> compressed(compressed_size);
    if (compress2(compressed.data(), &compressed_size, filtered.data(), length, Z_DEFAULT_COMPRESSION) != Z_OK)
    {
        return std::nullopt;
    }
    std::vector<u8> output{137, 80, 78, 71, 13, 10, 26, 10};
    std::vector<u8> header;
    AppendBigEndian(header, width);
    AppendBigEndian(header, height);
    header.insert(header.end(), {layout->depth, layout->type, 0, 0, 0});
    AppendChunk(output, "IHDR", header);
    auto remaining = std::span(compressed).first(compressed_size);
    while (!remaining.empty())
    {
        const auto chunk = remaining.first(std::min<size_t>(remaining.size(), 1 << 20));
        AppendChunk(output, "IDAT", chunk);
        remaining = remaining.subspan(chunk.size());
    }
    AppendChunk(output, "IEND", {});
    return output;
}
}  // namespace klvk
