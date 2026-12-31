#pragma once

#include <span>
#include <vector>

#include "edt/math/matrix.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/rhi/graphics.hpp"
#include "klvk/rhi/vertex_stream.hpp"

namespace klvk
{

using namespace edt::lazy_matrix_aliases;  // NOLINT

class CurveRenderer2d
{
public:
    struct ControlPoint
    {
        Vec2f position{};
        Vec4f color{};
    };

    // How overlapping coverage combines.
    enum class CompositeMode : u8
    {
        // Overlapping coverage unions (max): a few self-intersecting strokes read
        // as one silhouette with no double-blend. Correct only over a black clear.
        Union,
        // Overlapping coverage composites with alpha-over, so many stacked or
        // frame-accumulated strokes build up additively (e.g. a curve fractal that
        // accumulates into a persistent target). Correct over any background.
        Accumulate,
    };

    explicit CurveRenderer2d(
        rhi::Graphics& gpu,
        CompositeMode composite = CompositeMode::Union,
        rhi::Target target = rhi::Target::Display);
    CurveRenderer2d(const CurveRenderer2d&) = delete;
    CurveRenderer2d(CurveRenderer2d&&) = delete;

    void Draw(
        std::span<const ControlPoint> points,
        Vec2f viewport_size,
        const Mat3f& world_to_view,
        float thickness,
        float segment_pixel_length);

    void DrawBatch(
        std::span<const std::vector<ControlPoint>> curves,
        Vec2f viewport_size,
        const Mat3f& world_to_view,
        float thickness,
        float segment_pixel_length);

private:
    struct Segment
    {
        Vec2f start;
        Vec2f end;
        Vec4f start_color;
        Vec4f end_color;
    };

    void Begin(Vec2f viewport_size, float thickness, float segment_pixel_length);
    void Append(std::span<const ControlPoint> points, const Mat3f& world_to_view);
    void Submit();

    CompositeMode composite_;
    rhi::Graphics& gpu_;
    rhi::Pipeline pipeline_;
    rhi::VertexStream stream_{gpu_};
    std::vector<Segment> segments_;
    Vec2f viewport_size_{};
    float thickness_{};
    float segment_pixel_length_{};
};

}  // namespace klvk
