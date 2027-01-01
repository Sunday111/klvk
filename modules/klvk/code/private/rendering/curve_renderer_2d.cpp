#include "klvk/rendering/curve_renderer_2d.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "klvk/error_handling.hpp"

namespace klvk
{
namespace
{
template <typename V>
struct CatmullRom
{
    CatmullRom(V a, V b, V c, V d)
        : constant(b),
          linear(0.5f * (c - a)),
          quadratic(0.5f * (2.f * a - 5.f * b + 4.f * c - d)),
          cubic(0.5f * (3.f * (b - c) + d - a))
    {
    }

    [[nodiscard]] V Sample(float t) const { return constant + t * (linear + t * (quadratic + t * cubic)); }

    V constant;
    V linear;
    V quadratic;
    V cubic;
};

struct Constants
{
    Vec2f viewport_size;
    float thickness;
    float antialias;
};
}  // namespace

CurveRenderer2d::CurveRenderer2d(rhi::Graphics& gpu, CompositeMode composite, rhi::Target target)
    : composite_(composite),
      gpu_(gpu),
      pipeline_(gpu_.CreatePipeline({
          .vertex = gpu.GetApplication().GetShaderDir() / "klvk/curve2d.vert.slang",
          .fragment = gpu.GetApplication().GetShaderDir() / "klvk/curve2d.frag.slang",
          .bindings = {{.binding = 0, .stride = sizeof(Segment), .instance = true}},
          .attributes =
              {{.location = 0, .binding = 0, .format = rhi::VertexFormat::Float2, .offset = offsetof(Segment, start)},
               {.location = 1, .binding = 0, .format = rhi::VertexFormat::Float2, .offset = offsetof(Segment, end)},
               {.location = 2,
                .binding = 0,
                .format = rhi::VertexFormat::Float4,
                .offset = offsetof(Segment, start_color)},
               {.location = 3,
                .binding = 0,
                .format = rhi::VertexFormat::Float4,
                .offset = offsetof(Segment, end_color)}},
          .constant_bytes = sizeof(Constants),
          .blend = composite == CompositeMode::Union ? rhi::Blend::Max : rhi::Blend::Premultiplied,
          .target = target,
      }))
{
}

void CurveRenderer2d::Draw(
    std::span<const ControlPoint> points,
    Vec2f viewport_size,
    const Mat3f& world_to_view,
    float thickness,
    float segment_pixel_length)
{
    if (points.size() < 2) return;
    Begin(viewport_size, thickness, segment_pixel_length);
    Append(points, world_to_view);
    Submit();
}

void CurveRenderer2d::DrawBatch(
    std::span<const std::vector<ControlPoint>> curves,
    Vec2f viewport_size,
    const Mat3f& world_to_view,
    float thickness,
    float segment_pixel_length)
{
    Begin(viewport_size, thickness, segment_pixel_length);
    for (const auto& curve : curves) Append(curve, world_to_view);
    Submit();
}

void CurveRenderer2d::Begin(Vec2f viewport_size, float thickness, float segment_pixel_length)
{
    ErrorHandling::Ensure(
        std::isfinite(viewport_size.x()) && std::isfinite(viewport_size.y()) && viewport_size.x() > 0.f &&
            viewport_size.y() > 0.f,
        "CurveRenderer2d: viewport dimensions must be positive");
    ErrorHandling::Ensure(
        std::isfinite(thickness) && thickness > 0.f,
        "CurveRenderer2d: thickness must be finite and positive");
    ErrorHandling::Ensure(
        std::isfinite(segment_pixel_length) && segment_pixel_length > 0.f,
        "CurveRenderer2d: segment pixel length must be finite and positive");

    segments_.clear();
    viewport_size_ = viewport_size;
    thickness_ = thickness;
    segment_pixel_length_ = segment_pixel_length;
}

void CurveRenderer2d::Append(std::span<const ControlPoint> points, const Mat3f& world_to_view)
{
    if (points.size() < 2) return;
    auto project = [&](const ControlPoint& point)
    {
        const Vec3f clip = world_to_view.MatMul(Vec3f{point.position, 1.f});
        return Vec2f{clip.x() * viewport_size_.x(), clip.y() * viewport_size_.y()} * 0.5f;
    };

    auto a = project(points.front());
    auto b = a;
    auto c = project(points[1]);
    for (size_t i = 0; i + 1 < points.size(); ++i)
    {
        const auto next = std::min(i + 2, points.size() - 1);
        const auto d = project(points[next]);
        const CatmullRom positions(a, b, c, d);
        const CatmullRom colors(
            points[i == 0 ? 0 : i - 1].color,
            points[i].color,
            points[i + 1].color,
            points[next].color);
        const float requested = (c - b).Length() / segment_pixel_length_;
        ErrorHandling::Ensure(!std::isnan(requested), "CurveRenderer2d: invalid projected segment");
        const auto count = 2u * static_cast<u32>(std::ceil(0.5f * std::clamp(requested, 1.f, 64.f)));
        ErrorHandling::Ensure(segments_.size() <= std::numeric_limits<i32>::max() - count, "Too many curve segments");

        auto previous = b;
        auto previous_color = points[i].color;
        for (u32 j = 1; j < count; ++j)
        {
            const float t = static_cast<float>(j) / static_cast<float>(count);
            const auto position = positions.Sample(t);
            const auto color = colors.Sample(t);
            segments_.push_back(
                {.start = previous, .end = position, .start_color = previous_color, .end_color = color});
            previous = position;
            previous_color = color;
        }
        segments_.push_back(
            {.start = previous, .end = c, .start_color = previous_color, .end_color = points[i + 1].color});
        a = b;
        b = c;
        c = d;
    }
}

void CurveRenderer2d::Submit()
{
    if (segments_.empty()) return;
    const Constants constants{
        .viewport_size = viewport_size_,
        .thickness = thickness_,
        .antialias = composite_ == CompositeMode::Union ? 1.f : 0.f};
    gpu_.SetPipeline(pipeline_);
    gpu_.SetConstants(std::as_bytes(std::span{&constants, 1}));
    stream_.UploadAndBind(0, std::as_bytes(std::span{segments_}));
    gpu_.Draw(6, static_cast<u32>(segments_.size()));
}
}  // namespace klvk
