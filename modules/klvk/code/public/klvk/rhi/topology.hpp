#pragma once
#include <cstdint>

namespace klvk::rhi
{
enum class Topology : std::uint8_t
{
    TriangleList,
    TriangleStrip,
    TriangleFan,
    LineList,
    LineStrip,
    PointList
};
}  // namespace klvk::rhi
