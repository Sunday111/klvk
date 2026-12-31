#pragma once

#include <span>
#include <vector>

#include "edt/math/matrix.hpp"
#include "klvk/rhi/graphics.hpp"
#include "klvk/rhi/vertex_stream.hpp"

namespace klvk
{

using namespace edt::lazy_matrix_aliases;  // NOLINT

// Draws textured quads with a translation, scale and color per instance.
// Instances are collected on the CPU every frame and uploaded to a per-frame
// instance buffer, so the caller just re-adds everything each tick.
class InstancedSpriteRenderer2d
{
public:
    struct Instance
    {
        Vec2f translation{};
        Vec2f scale{};
        Vec4u8 color{};
        float rotation_radians = 0.f;
    };

    explicit InstancedSpriteRenderer2d(rhi::Graphics& gpu);
    InstancedSpriteRenderer2d(rhi::Graphics& gpu, edt::Vec2<uint32_t> size, std::span<const uint8_t> mask);
    [[nodiscard]] const rhi::Texture& GetMask() const noexcept { return mask_; }
    InstancedSpriteRenderer2d(const InstancedSpriteRenderer2d&) = delete;
    InstancedSpriteRenderer2d(InstancedSpriteRenderer2d&&) = delete;

    void Clear() { instances_.clear(); }

    void Add(const Vec2f& translation, const Vec4u8& color, const Vec2f& scale, float rotation_radians = 0.f)
    {
        instances_.push_back(
            {.translation = translation, .scale = scale, .color = color, .rotation_radians = rotation_radians});
    }

    [[nodiscard]] size_t GetInstanceCount() const noexcept { return instances_.size(); }

    void SetInstanceCount(size_t count) { instances_.resize(count); }
    [[nodiscard]] Instance& GetInstance(size_t index) { return instances_[index]; }

    // Records the draw into the frame that is currently recorded by the application.
    void Render(const Mat3f& world_to_view);

private:
    rhi::Graphics& gpu_;
    rhi::Texture mask_;
    rhi::Pipeline pipeline_;
    rhi::VertexStream stream_{gpu_};
    std::vector<Instance> instances_;
};

}  // namespace klvk
