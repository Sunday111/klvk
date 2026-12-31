#pragma once

#include <optional>
#include <span>

#include "klvk/image/image.hpp"

namespace klvk
{
struct ImageDecodeLimits
{
    edt::u64 max_pixels = 64ULL * 1024 * 1024;
};

[[nodiscard]] std::optional<ImageInfo> ReadImageInfo(std::span<const edt::u8> encoded);
[[nodiscard]] std::optional<DecodedImage> DecodeImage(
    std::span<const edt::u8> encoded,
    std::optional<PixelFormat> format = std::nullopt,
    ImageDecodeLimits limits = {});
}  // namespace klvk
