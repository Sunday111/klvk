#include <cmath>
#include <numbers>

#include "decoder.hpp"

namespace klvk::image
{
namespace
{
constexpr std::array<u8, 64> kZigzag{0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
                                     12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
                                     35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
                                     58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

u8 Clamp(double v)
{
    return static_cast<u8>(std::clamp(v + 0.5, 0., 255.));
}

struct Bits
{
    Reader& in;
    u32 available = 0;
    u32 byte = 0;
    u32 Get(u32 count)
    {
        u32 value = 0;
        while (count--)
        {
            if (!available)
            {
                byte = in.Byte();
                if (byte == 255) Require(in.Byte() == 0);
                available = 8;
            }
            value = value * 2 + ((byte >> --available) & 1);
        }
        return value;
    }
    int Signed(u32 count)
    {
        if (!count) return 0;
        const int v = static_cast<int>(Get(count));
        return v < (1 << (count - 1)) ? v + 1 - (1 << count) : v;
    }
};

struct Huffman
{
    std::array<u32, 16> first{}, limit{}, offset{};
    Bytes values;
    void Read(Reader& in)
    {
        u32 code = 0, total = 0;
        for (u32 n = 0; n < 16; ++n)
        {
            const u32 count = in.Byte();
            first[n] = code;
            offset[n] = total;
            total += count;
            code += count;
            Require(code < (2u << n));
            limit[n] = code;
            code *= 2;
        }
        Require(total <= 256);
        values = in.Take(total);
    }
    u32 Decode(Bits& bits) const
    {
        u32 code = 0;
        for (u32 n = 0; n < 16; ++n)
        {
            code = code * 2 + bits.Get(1);
            if (code >= first[n] && code < limit[n]) return values[offset[n] + code - first[n]];
        }
        throw InvalidImage{};
    }
};

using Block = std::array<int, 64>;
using Quant = std::array<u16, 64>;

void InverseTransform(const Block& coeff, const Quant& quant, u8* pixels, size_t stride)
{
    static const auto basis = []()
    {
        std::array<std::array<double, 8>, 8> values{};
        for (u32 x = 0; x < 8; ++x)
        {
            for (u32 k = 0; k < 8; ++k)
            {
                values[x][k] = k ? 0.5 * std::cos((2 * x + 1) * k * std::numbers::pi / 16) : std::sqrt(0.125);
            }
        }
        return values;
    }();
    std::array<std::array<double, 8>, 8> temp{};
    for (u32 y = 0; y < 8; ++y)
    {
        for (u32 k = 0; k < 8; ++k)
        {
            const double term = static_cast<double>(coeff[8 * y + k]) * quant[8 * y + k];
            if (term == 0.0) continue;
            for (u32 x = 0; x < 8; ++x) temp[y][x] += basis[x][k] * term;
        }
    }
    for (u32 y = 0; y < 8; ++y)
    {
        for (u32 x = 0; x < 8; ++x)
        {
            double v = 128;
            for (u32 k = 0; k < 8; ++k) v += basis[y][k] * temp[k][x];
            pixels[y * stride + x] = Clamp(v);
        }
    }
}

struct Component
{
    u32 id = 0, h = 0, v = 0, table = 0, cols = 0, rows = 0, width = 0, height = 0;
    const Huffman *dc = nullptr, *ac = nullptr;
    int predictor = 0;
    std::array<int, 64> progress{};
    std::vector<Block> blocks;
    std::vector<u8> pixels;
    Quant quant{};

    void Render()
    {
        Require(progress[0] >= 0);
        pixels.resize(blocks.size() * 64);
        const size_t stride = cols * 8;
        for (u32 y = 0; y < rows; ++y)
        {
            for (u32 x = 0; x < cols; ++x)
            {
                InverseTransform(blocks[y * cols + x], quant, pixels.data() + y * 8 * stride + x * 8, stride);
            }
        }
        std::vector<Block>().swap(blocks);
    }
    [[nodiscard]] double Sample(double x, double y) const
    {
        x = std::clamp(x * h - 0.5, 0., width - 1.);
        y = std::clamp(y * v - 0.5, 0., height - 1.);
        const auto left = static_cast<u32>(x), top = static_cast<u32>(y);
        const auto row = [&](u32 i)
        {
            const auto* p = pixels.data() + size_t{i} * cols * 8;
            return std::lerp(
                static_cast<double>(p[left]),
                static_cast<double>(p[std::min(left + 1, width - 1)]),
                x - left);
        };
        return std::lerp(row(top), row(std::min(top + 1, height - 1)), y - top);
    }
};

struct Scan
{
    u32 start{}, end{}, high{}, low{};
    bool progressive{};
    u32 remaining_eob_blocks = 0;

    void Refine(Bits& bits, int& value) const
    {
        const int step = 1 << low;
        if (bits.Get(1) && !(std::abs(value) & step)) value += value > 0 ? step : -step;
    }

    void Decode(Bits& bits, Component& c, Block& data)
    {
        const int step = 1 << low;
        if (!start)
        {
            if (high)
            {
                data[0] |= static_cast<int>(bits.Get(1)) * step;
            }
            else
            {
                const auto n = c.dc->Decode(bits);
                Require(n <= 11);
                c.predictor += bits.Signed(n);
                Require(std::abs(c.predictor) <= 32768);
                data[0] = c.predictor * step;
            }
        }
        u32 k = std::max(start, 1u);
        while (k <= end && !remaining_eob_blocks)
        {
            const auto symbol = c.ac->Decode(bits);
            u32 run = symbol >> 4;
            const auto n = symbol & 15;
            if (!n && run != 15)
            {
                Require(progressive || !run);
                remaining_eob_blocks = (1u << run) + bits.Get(run);
                break;
            }
            Require(n <= 10 && (!high || n <= 1));
            const int value = bits.Signed(n) * step;
            for (;;)
            {
                Require(k <= end);
                auto& term = data[kZigzag[k++]];
                if (high && term)
                {
                    Refine(bits, term);
                    continue;
                }
                if (!run)
                {
                    term = value;
                    break;
                }
                --run;
            }
        }
        if (remaining_eob_blocks)
        {
            if (high)
            {
                for (; k <= end; ++k)
                {
                    if (auto& value = data[kZigzag[k]]) Refine(bits, value);
                }
            }
            --remaining_eob_blocks;
        }
    }
};

struct Decoder
{
    std::array<Component, 4> components;
    std::array<Quant, 4> quant{};
    std::array<Huffman, 4> dc, ac;
    u32 width = 0, height = 0, count = 0, max_h = 1, max_v = 1, cols = 0, rows = 0, restart = 0;
    bool progressive = false;
    int adobe = -1;
    DecodedImage result;

    void Frame(Reader r, Request request)
    {
        Require(!count && r.Byte() == 8);
        height = r.Big16();
        width = r.Big16();
        count = r.Byte();
        Require(count == 1 || count == 3 || count == 4);
        u32 samples = 0;
        for (u32 i = 0; i < count; ++i)
        {
            auto& c = components[i];
            c.id = r.Byte();
            for (u32 j = 0; j < i; ++j) Require(components[j].id != c.id);
            const auto hv = r.Byte();
            c.h = hv >> 4;
            c.v = hv & 15;
            c.table = r.Byte();
            Require(c.h && c.v && c.h <= 4 && c.v <= 4 && c.table < 4);
            max_h = std::max(max_h, c.h);
            max_v = std::max(max_v, c.v);
            samples += c.h * c.v;
            c.progress.fill(-1);
        }
        Require(r.data.empty() && samples <= 10);
        result = request.Create({width, height}, count == 1 ? PixelFormat::R8 : PixelFormat::RGB8);
        if (request.info_only) return;
        cols = (width + 8 * max_h - 1) / (8 * max_h);
        rows = (height + 8 * max_v - 1) / (8 * max_v);
        for (u32 i = 0; i < count; ++i)
        {
            auto& c = components[i];
            c.cols = cols * c.h;
            c.rows = rows * c.v;
            c.width = (width * c.h + max_h - 1) / max_h;
            c.height = (height * c.v + max_v - 1) / max_v;
        }
    }

    void ReadScan(Reader r, Reader& in)
    {
        const u32 n = r.Byte();
        Require(n > 0 && n <= count);
        std::array<Component*, 4> group{};
        for (u32 i = 0; i < n; ++i)
        {
            const auto id = r.Byte(), table = r.Byte();
            Require((table >> 4) < 4 && (table & 15) < 4);
            for (u32 j = 0; j < count; ++j)
            {
                if (components[j].id == id) group[i] = &components[j];
            }
            Require(group[i] != nullptr);
            auto& c = *group[i];
            c.dc = &dc[table >> 4];
            c.ac = &ac[table & 15];
            c.predictor = 0;
            if (!c.quant[0]) c.quant = quant[c.table];
            Require(c.quant[0] != 0);
            if (c.blocks.empty()) c.blocks.resize(size_t{c.cols} * c.rows);
        }
        const u32 start = r.Byte(), end = r.Byte(), levels = r.Byte();
        Scan scan{.start = start, .end = end, .high = levels >> 4, .low = levels & 15, .progressive = progressive};
        Require(r.data.empty() && start <= end && end < 64 && scan.low <= 13);
        if (progressive)
        {
            Require((start ? n == 1 : end == 0) && (!scan.high || scan.high == scan.low + 1));
        }
        else
        {
            Require(!start && end == 63 && !levels);
        }
        for (u32 i = 0; i < n; ++i)
        {
            for (u32 k = start; k <= end; ++k)
            {
                auto& prior = group[i]->progress[k];
                Require(prior == (scan.high ? static_cast<int>(scan.high) : -1));
                prior = static_cast<int>(scan.low);
            }
        }
        const auto across = n == 1 ? (group[0]->width + 7) / 8 : cols;
        const auto down = n == 1 ? (group[0]->height + 7) / 8 : rows;
        Bits bits{.in = in};
        u32 marker = 0;
        for (u32 y = 0; y < down; ++y)
        {
            for (u32 x = 0; x < across; ++x)
            {
                const u32 index = y * across + x;
                if (restart && index && index % restart == 0)
                {
                    Require(in.Byte() == 255 && in.Byte() == 0xd0 + marker % 8);
                    ++marker;
                    bits.available = 0;
                    scan.remaining_eob_blocks = 0;
                    for (u32 i = 0; i < n; ++i) group[i]->predictor = 0;
                }
                for (u32 i = 0; i < n; ++i)
                {
                    auto& c = *group[i];
                    const u32 dx = n == 1 ? 1 : c.h, dy = n == 1 ? 1 : c.v;
                    for (u32 j = 0; j < dy; ++j)
                    {
                        for (u32 k = 0; k < dx; ++k) scan.Decode(bits, c, c.blocks[(y * dy + j) * c.cols + x * dx + k]);
                    }
                }
            }
        }
        Require(!scan.remaining_eob_blocks);
    }

    void Render()
    {
        Require(count != 0);
        for (u32 i = 0; i < count; ++i) components[i].Render();
        auto* out = result.pixels.data();
        const bool rgb =
            count == 3 &&
            (adobe == 0 || (components[0].id == 'R' && components[1].id == 'G' && components[2].id == 'B'));
        for (u32 y = 0; y < height; ++y)
        {
            for (u32 x = 0; x < width; ++x)
            {
                const auto sample = [&](u32 i)
                {
                    return components[i].Sample((x + 0.5) / max_h, (y + 0.5) / max_v);
                };
                const double a = sample(0);
                if (count == 1)
                {
                    *out++ = Clamp(a);
                    continue;
                }
                const double b = sample(1), c = sample(2);
                std::array<double, 3> color{a, b, c};
                if (!rgb && (count == 3 || adobe == 2))
                {
                    color = {
                        a + 1.402 * (c - 128),
                        a - 0.344136 * (b - 128) - 0.714136 * (c - 128),
                        a + 1.772 * (b - 128)};
                }
                if (count == 4)
                {
                    const double black = sample(3);
                    for (auto& v : color) v = (adobe == 0 ? v : 255 - v) * (adobe < 0 ? 255 - black : black) / 255;
                }
                for (auto v : color) *out++ = Clamp(v);
            }
        }
    }
};
}  // namespace

DecodedImage Jpeg(Reader in, Request request)
{
    in.Take(2);
    Decoder decoder;
    for (;;)
    {
        Require(in.Byte() == 255);
        auto marker = in.Byte();
        while (marker == 255) marker = in.Byte();
        if (marker == 0xd9) break;
        const auto size = in.Big16();
        Require(size >= 2);
        Reader r{in.Take(size_t{size} - 2)};
        switch (marker)
        {
        case 0xc0:
        case 0xc1:
        case 0xc2:
            decoder.progressive = marker == 0xc2;
            decoder.Frame(r, request);
            if (request.info_only) return decoder.result;
            break;
        case 0xdb:
            while (!r.data.empty())
            {
                const auto id = r.Byte();
                Require((id & 15) < 4 && (id >> 4) <= 1);
                auto& q = decoder.quant[id & 15];
                for (auto k : kZigzag)
                {
                    q[k] = id >> 4 ? r.Big16() : r.Byte();
                    Require(q[k] != 0);
                }
            }
            break;
        case 0xc4:
            while (!r.data.empty())
            {
                const auto id = r.Byte();
                Require((id & 15) < 4 && (id >> 4) <= 1);
                (id >> 4 ? decoder.ac : decoder.dc)[id & 15].Read(r);
            }
            break;
        case 0xdd:
            decoder.restart = r.Big16();
            Require(r.data.empty());
            break;
        case 0xda:
            decoder.ReadScan(r, in);
            break;
        case 0xee:
            if (r.data.size() >= 12 && StartsWith(r.data, "Adobe")) decoder.adobe = r.data[11];
            break;
        default:
            Require((marker >= 0xe0 && marker <= 0xef) || marker == 0xfe);
        }
    }
    decoder.Render();
    return std::move(decoder.result);
}
}  // namespace klvk::image
