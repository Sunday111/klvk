#pragma once

#include "kiki/draw.hpp"
#include "klvk/integral_aliases.hpp"
#if KLVK_ENABLE_VULKAN
#include "klvk/vulkan/vulkan.hpp"
#endif

namespace klvk::kiki_detail
{
using edt::Vec2f;

enum class Mode : u32  // NOLINT(performance-enum-size): matches the GPU vertex attribute.
{
    Solid,
    Glyph,
    Grayscale,
    Color,
    WideGrayscale,
    WideColor
};

struct Quad
{
    Vec2f origin;
    Vec2f horizontal;
    Vec2f vertical;
    Vec2f uv_min;
    Vec2f uv_max;
    kiki::Color color;
    Mode mode;
};
static_assert(sizeof(Quad) == 48);

struct Binding
{
#if KLVK_ENABLE_VULKAN
    vk::DescriptorSet set{};
#endif
#if KLVK_ENABLE_OPENGL
    u32 texture{};
    u32 sampler{};
#endif
    bool operator==(const Binding&) const = default;
};

struct ScissorRect
{
    i32 x, y;
    u32 width, height;
    bool operator==(const ScissorRect&) const = default;
};

struct Batch
{
    ScissorRect scissor;
    Binding descriptor;
    u32 first;
    u32 count;
};

}  // namespace klvk::kiki_detail
