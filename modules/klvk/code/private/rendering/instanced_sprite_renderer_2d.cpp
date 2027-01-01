#include "klvk/rendering/instanced_sprite_renderer_2d.hpp"

#include <array>
#include <limits>

#include "klvk/error_handling.hpp"
#include "klvk/integral_aliases.hpp"

namespace klvk
{
namespace
{
constexpr std::array<u8, 1> kSolid{255};
using Columns = std::array<edt::Vec4f, 3>;
}  // namespace

InstancedSpriteRenderer2d::InstancedSpriteRenderer2d(rhi::Graphics& gpu)
    : InstancedSpriteRenderer2d(gpu, {1, 1}, kSolid)
{
}

InstancedSpriteRenderer2d::InstancedSpriteRenderer2d(rhi::Graphics& gpu, edt::Vec2<u32> size, std::span<const u8> mask)
    : gpu_(gpu),
      mask_(gpu_.CreateR8(size, mask)),
      pipeline_(gpu_.CreatePipeline({
          .vertex = gpu.GetApplication().GetShaderDir() / "klvk/instanced_sprite.vert.slang",
          .fragment = gpu.GetApplication().GetShaderDir() / "klvk/instanced_sprite.frag.slang",
          .bindings = {{.binding = 0, .stride = sizeof(Instance), .instance = true}},
          .attributes =
              {{.location = 0,
                .binding = 0,
                .format = rhi::VertexFormat::Float2,
                .offset = offsetof(Instance, translation)},
               {.location = 1, .binding = 0, .format = rhi::VertexFormat::Float2, .offset = offsetof(Instance, scale)},
               {.location = 2, .binding = 0, .format = rhi::VertexFormat::RGBA8, .offset = offsetof(Instance, color)},
               {.location = 3,
                .binding = 0,
                .format = rhi::VertexFormat::Float,
                .offset = offsetof(Instance, rotation_radians)}},
          .textures = 1,
          .constant_bytes = sizeof(Columns),
          .blend = klvk::rhi::Blend::Straight,
      }))
{
}

void InstancedSpriteRenderer2d::Render(const Mat3f& world_to_view)
{
    if (instances_.empty()) return;
    ErrorHandling::Ensure(instances_.size() <= std::numeric_limits<i32>::max(), "Too many sprite instances");

    Columns columns{};
    for (size_t column = 0; column != columns.size(); ++column)
    {
        columns[column] = Vec4f{world_to_view.GetColumn(column), 0.f};
    }

    gpu_.SetPipeline(pipeline_);
    gpu_.SetConstants(std::as_bytes(std::span{columns}));
    gpu_.SetTexture(0, mask_);
    stream_.UploadAndBind(0, std::as_bytes(std::span{instances_}));
    gpu_.Draw(6, static_cast<u32>(instances_.size()));
}

}  // namespace klvk
