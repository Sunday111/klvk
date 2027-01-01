#include <charconv>

#include "decoder.hpp"

namespace klvk::image
{
namespace
{
u32 Number(Reader& r)
{
    const char* start = reinterpret_cast<const char*>(r.data.data());
    Require(!r.data.empty());
    u32 value = 0;
    const auto [end, error] = std::from_chars(start, start + r.data.size(), value);
    Require(error == std::errc{} && value);
    r.Take(static_cast<size_t>(end - start));
    return value;
}

void SkipSeparators(Reader& r)
{
    const auto is_space = [](u8 c)
    {
        return c == ' ' || (c >= 9 && c <= 13);
    };
    Require(!r.data.empty() && is_space(r.data[0]));
    while (!r.data.empty())
    {
        if (r.data[0] == '#')
        {
            const auto newline = std::ranges::find(r.data, '\n');
            Require(newline != r.data.end());
            r.Take(static_cast<size_t>(newline - r.data.begin()) + 1);
        }
        else if (is_space(r.data[0]))
        {
            r.Byte();
        }
        else
        {
            break;
        }
    }
}
}  // namespace

DecodedImage Ppm(Reader in, Request request)
{
    in.Take(2);
    SkipSeparators(in);
    const auto w = Number(in);
    SkipSeparators(in);
    const auto h = Number(in);
    SkipSeparators(in);
    const auto max = Number(in);
    Require(max == 255);
    const auto end = in.Byte();
    Require(end == ' ' || (end >= 9 && end <= 13));
    if (end == '\r' && StartsWith(in.data, "\n")) in.Byte();
    if (!request.info_only) Require(u64{w} * h <= in.data.size() / 3);
    auto result = request.Create({w, h}, PixelFormat::RGB8);
    if (!request.info_only)
    {
        const auto pixels = in.Take(result.pixels.size());
        std::ranges::copy(pixels, result.pixels.begin());
    }
    return result;
}
}  // namespace klvk::image
