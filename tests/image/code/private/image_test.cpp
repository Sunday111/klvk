#include <array>
#include <cmath>
#include <cstring>
#include <future>
#include <iostream>
#include <stdexcept>

#include "fixtures.hpp"
#include "klvk/image/image_decoder.hpp"
#include "klvk/image/image_encoder.hpp"

namespace
{
using edt::u16;
using edt::u32;
using edt::u8;
using klvk::DecodedImage;
using klvk::DecodeImage;
using klvk::EncodePng;
using klvk::PixelFormat;
using klvk::ReadImageInfo;
using Buffer = std::vector<u8>;
void Check(bool valid, const char* message)
{
    if (!valid) throw std::runtime_error(message);
}

DecodedImage Decode(std::span<const u8> bytes, PixelFormat format, edt::Vec2<u32> size)
{
    const auto info = ReadImageInfo(bytes);
    Check(info && info->format == format && info->size == size, "unexpected header");
    auto image = DecodeImage(bytes);
    Check(
        image && image->format == format && image->size == size &&
            image->pixels.size() == size.x() * size.y() * BytesPerPixel(format),
        "bad image");
    return std::move(*image);
}

void TestPpm()
{
    const Buffer bytes = {'P', '6', '\n', '2', ' ', '1', '\n', '2', '5', '5', '\n', 10, 20, 30, 40, 50, 60};
    auto image = Decode(bytes, PixelFormat::RGB8, {2, 1});
    Check(image.pixels == Buffer{10, 20, 30, 40, 50, 60}, "P6 samples");
    Check(!DecodeImage(bytes, {}, {1}) && DecodeImage(bytes, {}, {2}), "pixel limit");
    auto rgba = DecodeImage(bytes, PixelFormat::RGBA8);
    Check(rgba && rgba->pixels == Buffer{10, 20, 30, 255, 40, 50, 60, 255}, "RGBA conversion");
}

void TestPng()
{
    using enum PixelFormat;
    const auto rgba = Decode(fixtures::kInterlacedPng, RGBA8, {2, 2});
    Check(
        rgba.pixels == Buffer{255, 0, 0, 255, 0, 255, 0, 128, 0, 0, 255, 64, 4, 5, 6, 0},
        "interlaced PNG orientation or alpha");
    const auto indexed = Decode(fixtures::kIndexedPng, RGB8, {3, 2});
    Check(
        indexed.pixels == Buffer{255, 0, 0, 255, 0, 0, 255, 0, 0, 255, 0, 0, 255, 0, 0, 0, 0, 255},
        "palette indices");
    Check(Decode(fixtures::kGrayPng, R8, {2, 2}).pixels == Buffer(4, 255), "packed grayscale");
    const auto gray = Decode(fixtures::kGray16Png, R16, {2, 1});
    std::array<u16, 2> values{};
    std::memcpy(values.data(), gray.pixels.data(), sizeof(values));
    Check(values[0] == 0x1234 && values[1] == 0xabcd, "lost low bits of 16-bit samples");
    auto converted = DecodeImage(fixtures::kGray16Png, RGBA8);
    Check(converted && converted->pixels == Buffer{18, 18, 18, 255, 171, 171, 171, 255}, "16-bit conversion");
    converted = DecodeImage(fixtures::kInterlacedPng, RG8);
    Check(converted && converted->pixels == Buffer{76, 255, 150, 128, 29, 64, 5, 0}, "gray and alpha conversion");
    for (auto format : {R8, RG8, RGB8, RGBA8, R16, RG16, RGB16, RGBA16})
    {
        auto image = DecodeImage(fixtures::kInterlacedPng, format);
        Check(
            image && image->format == format && image->pixels.size() == 4 * BytesPerPixel(format),
            "requested layout");
    }
}

void TestPngEncoding()
{
    using enum PixelFormat;
    for (const auto format : {R8, RG8, RGB8, RGBA8, R16, RG16, RGB16, RGBA16})
    {
        DecodedImage image{{.size = {7, 5}, .format = format}, {}};
        const auto stride = 7 * BytesPerPixel(format);
        image.pixels.resize(5 * stride);
        for (size_t i = 0; i < image.pixels.size(); ++i)
        {
            image.pixels[i] = static_cast<u8>((i % stride) * 29 + (i / stride) / 2);
        }
        const auto png = EncodePng(image);
        Check(png && png->front() == 137, "PNG encoding failed");
        const auto decoded = Decode(*png, format, image.size);
        Check(decoded.pixels == image.pixels, "PNG round trip changed pixel values");
        image.pixels.pop_back();
        Check(!EncodePng(image), "accepted a partial row");
    }
    Check(!EncodePng({.size = {0, 1}, .format = RGB8}, {}), "accepted a zero width");
    Check(!EncodePng({.size = {1, 0}, .format = RGB8}, {}), "accepted a zero height");
    Check(!EncodePng({.size = {0xffffffffu, 0xffffffffu}, .format = RGBA16}, {}), "accepted oversized dimensions");
    Check(!EncodePng({.size = {1, 1}, .format = R8}, Buffer{1, 2}), "accepted excess pixel bytes");
}

void TestJpeg()
{
    const auto color = Decode(fixtures::kColorJpeg, PixelFormat::RGB8, {7, 5});
    constexpr std::array<int, 3> expected{204, 136, 68};
    for (size_t i = 0; i < color.pixels.size(); ++i)
    {
        Check(std::abs(color.pixels[i] - expected[i % 3]) <= 3, "JPEG colour outside rounding tolerance");
    }
    const auto gray = Decode(fixtures::kProgressiveJpeg, PixelFormat::R8, {17, 19});
    for (int y = 0; y < 19; ++y)
    {
        for (int x = 0; x < 17; ++x)
        {
            Check(
                std::abs(gray.pixels[static_cast<size_t>(y * 17 + x)] - y * 255 / 18) <= 3,
                "progressive JPEG gradient");
        }
    }
}

void TestFailures()
{
    Check(!ReadImageInfo({}) && !DecodeImage({}), "accepted empty image");
    for (const auto data :
         {std::span<const u8>(fixtures::kInterlacedPng),
          std::span<const u8>(fixtures::kColorJpeg),
          std::span<const u8>(fixtures::kProgressiveJpeg)})
    {
        for (size_t n = 0; n < data.size(); ++n) Check(!DecodeImage(data.first(n)), "accepted incomplete image");
        Check(!DecodeImage(data, {}, {0}), "zero pixel budget");
        Check(ReadImageInfo(data.first(data.size() - 2)).has_value(), "metadata requires entire image");
    }
    auto corrupt = fixtures::kInterlacedPng;
    corrupt[45] ^= 1;
    Check(!DecodeImage(corrupt), "invalid PNG checksum");
    const std::string_view huge = "P6\n4294967295 4294967295\n255\n";
    Check(!DecodeImage(Buffer(huge.begin(), huge.end())), "oversized PPM");
    const Buffer unknown = {'G', 'I', 'F', '8', '9', 'a', 1, 0, 1, 0};
    Check(!ReadImageInfo(unknown) && !DecodeImage(unknown), "unsupported image");
    auto bytes = Buffer(fixtures::kInterlacedPng.begin(), fixtures::kInterlacedPng.end());
    auto image = DecodeImage(bytes);
    bytes.assign(bytes.size(), 0);
    Check(image && image->pixels[0] == 255, "decoded pixels borrowed input");
}
}  // namespace
int main()
{
    auto png = std::async(std::launch::async, TestPng);
    TestPngEncoding();
    TestJpeg();
    png.get();
    TestPpm();
    TestFailures();
    std::cout << "Image decoding tests passed\n";
}
