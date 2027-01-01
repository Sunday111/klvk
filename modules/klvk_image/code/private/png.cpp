#include <zlib.h>

#include <cmath>

#include "decoder.hpp"

namespace klvk::image
{
namespace
{
struct Pass
{
    u32 x, y, dx, dy;
};
constexpr std::array<Pass, 7> kAdam7{
    {{.x = 0, .y = 0, .dx = 8, .dy = 8},
     {.x = 4, .y = 0, .dx = 8, .dy = 8},
     {.x = 0, .y = 4, .dx = 4, .dy = 8},
     {.x = 2, .y = 0, .dx = 4, .dy = 4},
     {.x = 0, .y = 2, .dx = 2, .dy = 4},
     {.x = 1, .y = 0, .dx = 2, .dy = 2},
     {.x = 0, .y = 1, .dx = 1, .dy = 2}}};

int Paeth(int a, int b, int c)
{
    const int da = std::abs(b - c), db = std::abs(a - c), dc = std::abs(a + b - 2 * c);
    if (da <= db && da <= dc) return a;
    return db <= dc ? b : c;
}

void Unfilter(std::span<u8> row, Bytes previous, size_t step, u8 filter)
{
    Require(filter <= 4);
    if (!filter) return;
    for (size_t i = 0; i < row.size(); ++i)
    {
        const int a = i >= step ? row[i - step] : 0;
        const int b = previous.empty() ? 0 : previous[i];
        const int c = i >= step && !previous.empty() ? previous[i - step] : 0;
        int delta = 0;
        switch (filter)
        {
        case 1:
            delta = a;
            break;
        case 2:
            delta = b;
            break;
        case 3:
            delta = (a + b) / 2;
            break;
        case 4:
            delta = Paeth(a, b, c);
            break;
        }
        row[i] = static_cast<u8>(row[i] + delta);
    }
}

struct PngHeader
{
    u32 width, height;
    u8 depth, type;
    bool interlaced;
    u32 channels;
    Bytes palette, transparency;

    [[nodiscard]] PixelFormat Format() const
    {
        using enum PixelFormat;
        const bool alpha = type == 4 || type == 6 || !transparency.empty();
        if (type == 0 || type == 4) return depth == 16 ? (alpha ? RG16 : R16) : (alpha ? RG8 : R8);
        return depth == 16 ? (alpha ? RGBA16 : RGB16) : (alpha ? RGBA8 : RGB8);
    }

    template <class F>
    void Rows(F visit) const
    {
        const auto pass = [&](Pass p)
        {
            if (width <= p.x || height <= p.y) return;
            const u32 count = 1 + (width - p.x - 1) / p.dx;
            const u64 bytes = (u64{count} * channels * depth + 7) / 8;
            visit(p, count, bytes, 1 + (height - p.y - 1) / p.dy);
        };
        if (interlaced)
        {
            for (auto p : kAdam7) pass(p);
        }
        else
        {
            pass({0, 0, 1, 1});
        }
    }

    void Expand(Bytes row, u32 count, u8* dst, size_t stride) const
    {
        if (depth == 8 && type != 3 && transparency.empty() && stride == channels)
        {
            std::memcpy(dst, row.data(), row.size());
            return;
        }
        size_t bit = 0;
        const auto sample = [&]() -> u16
        {
            const auto index = bit / 8;
            bit += depth;
            if (depth == 16) return static_cast<u16>((row[index] << 8) | row[index + 1]);
            return (row[index] >> ((8 - bit % 8) % 8)) & ((1u << depth) - 1);
        };
        for (u32 x = 0; x < count; ++x)
        {
            auto* out = dst + x * stride;
            if (type == 3)
            {
                const auto index = sample();
                Require(index < palette.size() / 3);
                std::memcpy(out, palette.data() + 3 * index, 3);
                if (!transparency.empty()) out[3] = index < transparency.size() ? transparency[index] : 255;
                continue;
            }
            Reader key{transparency};
            bool transparent = !transparency.empty();
            for (u32 c = 0; c < channels; ++c)
            {
                const auto v = sample();
                if (transparent && key.Big16() != v) transparent = false;
                if (depth == 16)
                {
                    Store16(out + 2 * c, v);
                }
                else
                {
                    out[c] = static_cast<u8>(v * 255u / ((1u << depth) - 1));
                }
            }
            if (!transparency.empty())
            {
                if (depth == 16)
                {
                    Store16(out + 2 * channels, transparent ? 0 : 65535);
                }
                else
                {
                    out[channels] = transparent ? 0 : 255;
                }
            }
        }
    }

    void Decode(Bytes compressed, DecodedImage& result) const
    {
        u64 size = 0;
        Rows([&](Pass, u32, u64 bytes, u32 rows) { size += (bytes + 1) * rows; });
        Require(
            size <= std::vector<u8>{}.max_size() && size <= std::numeric_limits<uLongf>::max() &&
            compressed.size() <= std::numeric_limits<uLong>::max());
        std::vector<u8> raw(static_cast<size_t>(size));
        uLongf actual = size;
        uLong consumed = compressed.size();
        Require(
            uncompress2(raw.data(), &actual, compressed.data(), &consumed) == Z_OK && actual == size &&
            consumed == compressed.size());
        const auto pixel = BytesPerPixel(result.format);
        size_t pos = 0;
        Rows(
            [&](Pass p, u32 count, size_t bytes, u32 rows)
            {
                Bytes previous;
                for (u32 y = 0; y < rows; ++y)
                {
                    const u8 filter = raw[pos++];
                    auto row = std::span(raw).subspan(pos, bytes);
                    pos += bytes;
                    Unfilter(row, previous, (channels * depth + 7) / 8, filter);
                    const size_t start = (size_t{p.y + y * p.dy} * width + p.x) * pixel;
                    Expand(row, count, result.pixels.data() + start, p.dx * pixel);
                    previous = row;
                }
            });
    }
};
}  // namespace

DecodedImage Png(Reader in, Request request)
{
    in.Take(8);
    PngHeader h{};
    bool header = false, started = false, ended = false;
    std::vector<u8> compressed;
    for (;;)
    {
        const u32 length = in.Big32();
        Require(length <= 0x7fffffff);
        const auto tag = in.Take(4);
        const std::string_view name(reinterpret_cast<const char*>(tag.data()), 4);
        if (name == "IDAT")
        {
            Require(header && !ended && (h.type != 3 || !h.palette.empty()));
            if (request.info_only) return request.Create({h.width, h.height}, h.Format());
        }
        const auto data = in.Take(length);
        Require(in.Big32() == crc32(crc32(0, tag.data(), 4), data.data(), length));
        Require(header || name == "IHDR");
        if (started && name != "IDAT") ended = true;
        if (name == "IHDR")
        {
            Require(!header && length == 13);
            header = true;
            Reader r{data};
            h.width = r.Big32();
            h.height = r.Big32();
            h.depth = r.Byte();
            h.type = r.Byte();
            Require(h.width <= 0x7fffffff && h.height <= 0x7fffffff);
            Require(r.Big16() == 0 && data[12] <= 1);
            h.interlaced = data[12] != 0;
            Require(
                h.depth == 8 || h.depth == 16 ||
                ((h.type == 0 || h.type == 3) && (h.depth == 1 || h.depth == 2 || h.depth == 4)));
            switch (h.type)
            {
            case 0:
                h.channels = 1;
                break;
            case 2:
                h.channels = 3;
                break;
            case 3:
                Require(h.depth <= 8);
                h.channels = 1;
                break;
            case 4:
                h.channels = 2;
                break;
            case 6:
                h.channels = 4;
                break;
            default:
                throw InvalidImage{};
            }
        }
        else if (name == "PLTE")
        {
            Require(
                !started && h.palette.empty() && h.transparency.empty() && length && length <= 768 && length % 3 == 0 &&
                h.type != 0 && h.type != 4);
            if (h.type == 3) Require(length / 3 <= (1u << h.depth));
            h.palette = data;
        }
        else if (name == "tRNS")
        {
            Require(
                !started && h.transparency.empty() &&
                ((h.type == 0 && length == 2) || (h.type == 2 && length == 6) ||
                 (h.type == 3 && length && length <= h.palette.size() / 3)));
            h.transparency = data;
        }
        else if (name == "IDAT")
        {
            started = true;
            compressed.insert(compressed.end(), data.begin(), data.end());
        }
        else if (name == "IEND")
        {
            Require(started && !length && in.data.empty());
            auto result = request.Create({h.width, h.height}, h.Format());
            h.Decode(compressed, result);
            return result;
        }
        else
        {
            Require((tag[0] & 32) != 0);
        }
    }
}
}  // namespace klvk::image
