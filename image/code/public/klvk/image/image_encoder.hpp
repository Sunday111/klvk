#pragma once

#include <optional>
#include <span>

#include "klvk/image/image.hpp"

namespace klvk
{
[[nodiscard]] std::optional<std::vector<edt::u8>> EncodePng(const ImageInfo& info, std::span<const edt::u8> pixels);

[[nodiscard]] inline std::optional<std::vector<edt::u8>> EncodePng(const DecodedImage& image)
{
    return EncodePng(image, image.pixels);
}
}  // namespace klvk
