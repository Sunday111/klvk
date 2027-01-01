#include <edt/math/matrix.hpp>

#include "klvk/application.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/rhi/graphics.hpp"
#include "klvk/window.hpp"

namespace
{

using namespace edt::lazy_matrix_aliases;  // NOLINT

// Matches the constant block in star_winding.vert and cover.vert.
struct PushConstants
{
    Vec2f translation{};
    float scale = 1.f;
    float padding = 0.f;
    Vec4f color{};
};

// Vertices of the fan that sweeps the star outline: three triangles from the
// first of five points.
constexpr u32 kWindingVertexCount = 9;
constexpr u32 kCoverVertexCount = 6;

// Winding numbers never exceed the point count, so a single bit is enough for
// the parity rule and the low nibble is enough for the non-zero rule.
constexpr u32 kNonZeroWriteMask = 0x0F;
constexpr u32 kEvenOddWriteMask = 0x01;

// Draws one self-intersecting star under each fill rule. The core of the star is
// wound twice, so it is inside under the non-zero rule and a hole under even-odd.
class StencilApp : public klvk::Application
{
    [[nodiscard]] klvk::rhi::Requirements GetGraphicsRequirements() const override
    {
        klvk::rhi::Requirements requirements;
        requirements[klvk::rhi::Feature::Stencil] = true;
        return requirements;
    }

    void Initialize() override
    {
        klvk::Application::Initialize();

        SetClearColor({0.05f, 0.05f, 0.08f, 1.f});
        SetStencilBufferEnabled(true);
        GetWindow().SetSize(1000, 500);
        GetWindow().SetTitle("Stencil");

        using enum klvk::rhi::StencilOp;
        const auto shader_dir = GetShaderDir() / "stencil";
        auto winding = [&](klvk::rhi::Stencil stencil)
        {
            return gpu_.CreatePipeline({
                .vertex = shader_dir / "star_winding.vert.slang",
                .fragment = shader_dir / "star_winding.frag.slang",
                .constant_bytes = sizeof(PushConstants),
                .stencil = stencil,
                .color_write = false,
            });
        };
        // Front and back faces cancel for signed winding. Parity toggles a single bit instead.
        non_zero_pipeline_ = winding({
            .compare = klvk::rhi::StencilCompare::Always,
            .front_pass = IncrementWrap,
            .back_pass = DecrementWrap,
            .write_mask = kNonZeroWriteMask,
        });
        even_odd_pipeline_ = winding({
            .compare = klvk::rhi::StencilCompare::Always,
            .front_pass = Invert,
            .back_pass = Invert,
            .write_mask = kEvenOddWriteMask,
        });

        // Reset every covered stencil value so the next shape starts with a clean slate.
        cover_pipeline_ = gpu_.CreatePipeline({
            .vertex = shader_dir / "cover.vert.slang",
            .fragment = shader_dir / "cover.frag.slang",
            .constant_bytes = sizeof(PushConstants),
            .stencil =
                {.compare = klvk::rhi::StencilCompare::NotEqual,
                 .front_pass = Zero,
                 .back_pass = Zero,
                 .fail = Zero,
                 .depth_fail = Zero},
        });
    }

    void DrawStar(const PushConstants& push_constants, const klvk::rhi::Pipeline& winding_pipeline)
    {
        const auto bytes = std::as_bytes(std::span{&push_constants, 1});
        gpu_.SetPipeline(winding_pipeline);
        gpu_.SetConstants(bytes);
        gpu_.Draw(kWindingVertexCount);
        gpu_.SetPipeline(cover_pipeline_);
        gpu_.SetConstants(bytes);
        gpu_.Draw(kCoverVertexCount);
    }

    void Tick() override
    {
        klvk::Application::Tick();

        DrawStar({.translation = {-0.5f, 0.f}, .scale = 0.4f, .color = {0.35f, 0.75f, 1.f, 1.f}}, non_zero_pipeline_);
        DrawStar({.translation = {0.5f, 0.f}, .scale = 0.4f, .color = {1.f, 0.6f, 0.25f, 1.f}}, even_odd_pipeline_);
    }

private:
    klvk::rhi::Graphics gpu_{*this};
    klvk::rhi::Pipeline non_zero_pipeline_, even_odd_pipeline_, cover_pipeline_;
};

void Main(int argc, char** argv)
{
    StencilApp app;
    app.RunWithArguments(argc, argv);
}

}  // namespace

int main(int argc, char** argv)
{
    return klvk::ErrorHandling::InvokeAndCatchAll(Main, argc, argv);
}
