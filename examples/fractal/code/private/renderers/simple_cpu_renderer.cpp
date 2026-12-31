#include "simple_cpu_renderer.hpp"

#include "../fractal_settings.hpp"

SimpleCpuRenderer::SimpleCpuRenderer(klvk::rhi::Graphics& graphics, const std::filesystem::path& shaders)
    : pipeline_(CreateFullscreenPipeline(graphics, shaders, "textured_quad.frag.slang"))
{
}

void SimpleCpuRenderer::Render(
    klvk::rhi::Graphics& graphics,
    const FractalSettings& settings,
    const FractalPalette& palette)
{
    const ImageInputs input{
        .screen_to_world = FractalScreenToWorld(settings),
        .resolution = settings.viewport.size,
        .constant = settings.fractal_constant,
        .power = settings.fractal_power,
        .palette_id = palette.texture.Id(),
    };
    if (input != previous_)
    {
        const auto [w, h] = input.resolution.Cast<size_t>().Tuple();
        pixels_.resize(w * h);
        for (size_t y = 0; y != h; ++y)
        {
            for (size_t x = 0; x != w; ++x)
            {
                auto z = edt::Math::TransformPos(input.screen_to_world, edt::Vec2<size_t>{x, y}.Cast<float>());
                size_t i = 0;
                while (i + 1 < palette.colors.size())
                {
                    auto p = edt::Math::ComplexPower(z, input.power) + input.constant;
                    if (p.SquaredLength() > 4) break;
                    z = p;
                    ++i;
                }
                pixels_[y * w + x] = palette.colors[i];
            }
        }

        texture_ = UploadPixels(graphics, input.resolution, pixels_);
        previous_ = input;
    }
    graphics.SetPipeline(pipeline_);
    graphics.SetTexture(0, texture_);
    graphics.Draw(6);
}
