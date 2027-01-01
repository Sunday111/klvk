#include "simple_gpu_renderer.hpp"

#include "../fractal_settings.hpp"

namespace
{
struct FractalConstants
{
    std::array<edt::Vec4f, 3> screen_to_world_columns{};
    edt::Vec2f resolution{};
    edt::Vec2f julia_constant{};
    edt::Vec2f fractal_power{};
    int32_t max_iterations{};
    int32_t inside_out_space{};
    int32_t color_mode{};
    int32_t quadratic{};
    std::array<int32_t, 2> padding{};
};
static_assert(sizeof(FractalConstants) == 96);
}  // namespace

SimpleGpuRenderer::SimpleGpuRenderer(klvk::rhi::Graphics& graphics, const std::filesystem::path& shaders)
    : pipeline_(CreateFullscreenPipeline(graphics, shaders, "fractal.frag.slang", sizeof(FractalConstants)))
{
}

void SimpleGpuRenderer::Render(
    klvk::rhi::Graphics& graphics,
    const FractalSettings& settings,
    const FractalPalette& palette,
    Iteration iteration)
{
    const auto screen_to_world = FractalScreenToWorld(settings);
    FractalConstants constants{
        .resolution = settings.viewport.size.Cast<float>(),
        .julia_constant = settings.fractal_constant,
        .fractal_power = settings.fractal_power,
        .max_iterations = static_cast<int32_t>(palette.colors.size() - 1),
        .inside_out_space = settings.inside_out_space ? 1 : 0,
        .color_mode = settings.color_mode,
        .quadratic = iteration == Iteration::Quadratic ? 1 : 0,
    };
    for (size_t column = 0; column != 3; ++column)
    {
        constants.screen_to_world_columns[column] = edt::Vec4f{screen_to_world.GetColumn(column), 0.f};
    }

    graphics.SetPipeline(pipeline_);
    graphics.SetTexture(0, palette.texture);
    graphics.SetConstants(std::as_bytes(std::span{&constants, 1}));
    graphics.Draw(6);
}
