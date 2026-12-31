#pragma once

#include "kiki/draw.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/vulkan/vulkan.hpp"

namespace klvk::kiki_detail
{
using edt::Vec2f;

enum class Mode : u32
{
    Solid,
    Glyph,
    Grayscale,
    Color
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
    vk::DescriptorSet set{};
    u32 texture{};
    u32 sampler{};
    bool operator==(const Binding&) const = default;
};

struct Batch
{
    vk::Rect2D scissor;
    Binding descriptor;
    u32 first;
    u32 count;
};

}  // namespace klvk::kiki_detail
